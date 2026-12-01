"""Derive the dedicated-server engine layout from the pinned client layout.

Usage:
    python tools/derive_server_profile.py [client.exe] [server.exe]

For each client RVA the tool:
  * locates the instructions that reference it with a RIP-relative operand,
  * builds a signature with the 32-bit displacement masked,
  * finds the same instruction in the server image,
  * reads the server's displacement back and reports the server RVA.

Code RVAs are also anchored directly by byte match. Results are candidates:
confirm the ones the injector's preflight accepts, then update
src/target_profile.hpp. This tool is read-only and does not touch a running
process.
"""
import sys
import pefile

DEFAULT_CLIENT = r"C:\Program Files (x86)\Steam\steamapps\common\Arma 3\arma3_x64.exe"
DEFAULT_SERVER = r"C:\Program Files (x86)\Steam\steamapps\common\Arma 3\arma3server_x64.exe"

# name -> client RVA (from the pinned IDB)
GLOBALS = {
    "allocator_global": 0x20880C8,
    "game_state_global": 0x208C080,
    "world_global": 0x22116A8,
    "gamevalue_vtable": 0x1A901D8,
}
# name -> (client RVA, server RVA) already matched by a direct code anchor
CODE_ANCHORS = {
    "compile_handler": (0x2E4F90, 0x4AB050),
    "code_ctor": (0x2EE2C0, 0x272BD0),
    "spawn_handler": (0x52E800, 0x4ABBB0),
}


class Image:
    def __init__(self, path):
        pe = pefile.PE(path, fast_load=True)
        self.base = pe.OPTIONAL_HEADER.ImageBase
        self.size = 0
        self.sections = []
        for s in pe.sections:
            end = s.VirtualAddress + max(s.Misc_VirtualSize, s.SizeOfRawData)
            self.size = max(self.size, end)
            self.sections.append((s.VirtualAddress, end, s.PointerToRawData,
                                  s.SizeOfRawData, s.Name.rstrip(b"\0").decode("latin1"),
                                  s.Characteristics))
        self.buf = bytearray(self.size)
        for vs, ve, fo, raw, name, ch in self.sections:
            data = pe.__data__[fo:fo + raw]
            self.buf[vs:vs + len(data)] = data
        self.text = [(vs, ve) for vs, ve, fo, raw, name, ch in self.sections
                     if ch & 0x20000000]

    def section_of(self, rva):
        for vs, ve, fo, raw, name, ch in self.sections:
            if vs <= rva < ve:
                return name
        return "?"

    def in_text(self, rva):
        return any(vs <= rva < ve for vs, ve in self.text)

    def qword(self, rva):
        return int.from_bytes(self.buf[rva:rva + 8], "little")


def rip_refs(img, target_rva, limit=32):
    """Every modrm position whose RIP-relative target equals target_rva."""
    out = []
    for start, end in img.text:
        end = min(end, img.size - 5)
        for q in range(start + 1, end):
            if (img.buf[q] & 0xC7) != 0x05:
                continue
            disp = int.from_bytes(img.buf[q + 1:q + 5], "little", signed=True)
            if q + 5 + disp == target_rva:
                out.append(q)
                if len(out) >= limit:
                    return out
    return out


def match_in_server(client, server, q, before=2, after=10):
    ws = max(0, q - before)
    we = min(client.size, q + 5 + after)
    pat = bytes(client.buf[ws:we])
    rel = q - ws
    head = pat[:rel + 1]
    tail_at = rel + 5
    tail = pat[tail_at:]
    if len(head) < 2:
        return []
    out, start, blob = [], 0, bytes(server.buf)
    while True:
        i = blob.find(head, start)
        if i < 0:
            break
        start = i + 1
        if i + tail_at + len(tail) > server.size:
            continue
        if tail and blob[i + tail_at:i + tail_at + len(tail)] != tail:
            continue
        sq = i + rel
        if not server.in_text(sq):
            continue
        disp = int.from_bytes(blob[sq + 1:sq + 5], "little", signed=True)
        out.append((sq, sq + 5 + disp))
    return out


def main():
    client_path = sys.argv[1] if len(sys.argv) > 1 else DEFAULT_CLIENT
    server_path = sys.argv[2] if len(sys.argv) > 2 else DEFAULT_SERVER
    c, s = Image(client_path), Image(server_path)
    print(f"client {client_path} size=0x{c.size:x}")
    print(f"server {server_path} size=0x{s.size:x}\n")

    print("code anchors (client -> server):")
    for name, (crva, srva) in CODE_ANCHORS.items():
        same = c.buf[crva:crva + 16] == s.buf[srva:srva + 16]
        print(f"  {name:18} 0x{crva:08x} -> 0x{srva:08x}  head_match={same}")
    print()

    for name, grva in GLOBALS.items():
        print(f"{name} (client 0x{grva:08x}, {c.section_of(grva)})")
        refs = rip_refs(c, grva)
        votes = {}
        for q in refs:
            for before in (2, 3, 4, 6):
                for _sq, target in match_in_server(c, s, q, before=before):
                    votes[target] = votes.get(target, 0) + 1
        if not votes:
            print("  no candidate (binary may differ in this path)\n")
            continue
        for rva, n in sorted(votes.items(), key=lambda kv: -kv[1])[:6]:
            note = ""
            if name == "gamevalue_vtable":
                first = s.qword(rva)
                note = f" first_entry_text={s.in_text(first - s.base)}"
            elif name in ("allocator_global", "game_state_global", "world_global"):
                note = f" section={s.section_of(rva)}"
            print(f"  0x{rva:08x}  votes={n}{note}")
        print()

    print("Note: runtime pointers (world, game state) are null at rest in the")
    print("file; use the injector preflight to confirm a live candidate.")


if __name__ == "__main__":
    main()