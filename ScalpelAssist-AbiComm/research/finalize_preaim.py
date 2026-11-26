from pathlib import Path
p=Path('src/main.cpp');s=p.read_text(encoding='utf-8')
s=s.replace('TankShellRuntime','PreaimRuntime')
s=s.replace('(std::wstring_view(argv[1])==L"--preaim-check" || std::wstring_view(argv[1])==L"--preaim-actuator-check")','std::wstring_view(argv[1])==L"--preaim-check"')
a=s.index('            if(std::wstring_view(argv[1])==L"--preaim-actuator-check") {')
b=s.index('            return 0;\n        }\n        if(argc==2 && std::wstring_view(argv[1])==L"--weapon-check")',a)
s=s[:a]+s[b:]
p.write_text(s,encoding='utf-8')
p=Path('src/build_profile.hpp');s=p.read_text(encoding='utf-8');s=s.replace('2026-11-26.guided-missile-16','2026-11-26.preaim-esp-lock');p.write_text(s,encoding='utf-8')
p=Path('src/menu/index.html');s=p.read_text(encoding='utf-8');s=s.replace('Авиационные пули → выбранный самолёт (ЛКМ)','Пули авиационной турели — наведение до выстрела');s=s.replace('Снаряды / гранаты / СПГ-9 / Tigris → наземная и воздушная техника (ЛКМ)','Пушки и пулемёты башни — наведение до выстрела');s=s.replace('Точность автопушек / СПГ-9 / Tigris / Marshal / Kamysh:','Точность наведения башни:');s=s.replace('Коррекция применяется к каждому боеприпасу. 100% — штатная точка модели; ниже — большее отклонение (до 20 м).','Наведите прицел на рамку ESP и нажмите T: выбранная рамка станет красной. Наведение постоянно до снятия лока; повторный T на цели или T вне рамок снимает лок. После выстрела траектория не меняется. 100% — точка модели; ниже — отклонение до 20 м.');s=s.replace('Запуск по выбранной цели','Лок ESP: T · Пуск ракеты');p.write_text(s,encoding='utf-8')
