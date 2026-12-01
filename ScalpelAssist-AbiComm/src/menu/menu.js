(() => {
  const element = (id) => document.getElementById(id);
  document.querySelectorAll('[data-tab]').forEach(button => button.addEventListener('click', () => {
    document.querySelectorAll('[data-panel]').forEach(panel => panel.hidden = panel.dataset.panel !== button.dataset.tab);
    document.querySelectorAll('[data-tab]').forEach(tab => tab.setAttribute('aria-pressed', String(tab === button)));
    document.querySelector('[data-configuration]').hidden = !['assist', 'esp'].includes(button.dataset.tab);
  }));
  const bridge = window.chrome?.webview;
  const espFields = element('esp-fields');
  const espStatus = element('esp-status');
  const espToggles = ['enabled', 'boxes', 'labels', 'distances', 'missiles', 'auto_scalpel', 'shells', 'bullets', 'guide_enabled', 'show_players', 'show_vehicles', 'show_weapons', 'show_teammates', 'show_civilians', 'show_unknown','show_planes','show_helicopters','show_tanks','show_armor','show_cars','show_motorcycles','show_boats','show_submarines','show_parachutes','show_other_vehicles'];
  const percentKeys = ['bullet_accuracy', 'shell_accuracy'];
  percentKeys.forEach((key) => element(`esp-${key}`).addEventListener('input', () => {
    element(`value-${key}`).textContent = `${element(`esp-${key}`).value}%`;
  }));
  const journal = element('journal');
  const empty = element('empty');
  const captureHint = element('capture').textContent;
  const logLimit = 64000;
  let logLength = 0;

  if (!bridge) {
    element('status').dataset.tone = 'error';
    element('status-text').textContent = 'Open in ScalpelControl';
    return;
  }

  function clearJournal() {
    journal.replaceChildren(empty);
    logLength = 0;
  }

  function append(line) {
    const follow = journal.scrollHeight - journal.scrollTop - journal.clientHeight < 24;
    empty.remove();
    const entry = document.createElement('p');
    entry.textContent = line;
    journal.append(entry);
    logLength += line.length + 1;
    while (logLength > logLimit && journal.firstElementChild !== entry) {
      logLength -= journal.firstElementChild.textContent.length + 1;
      journal.firstElementChild.remove();
    }
    if (follow) journal.scrollTop = journal.scrollHeight;
  }

  bridge.addEventListener('message', ({data}) => {
    switch (data.kind) {
      case 'state':
        element('status').dataset.tone = data.tone;
        element('status-text').textContent = data.status;
        element('capture').textContent = data.capture || captureHint;
        element('start').disabled = data.busy;
        element('diagnostic').disabled = data.busy;
        element('stop').disabled = !data.canStop;
        element('sqf').disabled = data.sqfBusy;
        element('native-hen').disabled = data.sqfBusy;
        element('micro-oscillation-start').disabled = data.sqfBusy || data.microRunning;
        element('micro-oscillation-stop').disabled = data.sqfBusy || !data.microRunning;
        element('probe-marker').disabled = data.sqfBusy;
        element('run-custom-sqf').disabled = data.sqfBusy;
        element('hint-all').disabled = data.sqfBusy;
        element('code4-price-probe').disabled = data.sqfBusy;
        element('ru2-server-probe').disabled = data.sqfBusy;
        element('tank-shell').disabled = data.busy;
        element('infinite-ammo').disabled = data.sqfBusy;
        element('shikra').disabled = data.sqfBusy;
        element('xian').disabled = data.sqfBusy;
        element('gryphon').disabled = data.sqfBusy;
        element('hunter').disabled = data.sqfBusy;
        element('offroad').disabled = data.sqfBusy;
        element('quadbike').disabled = data.sqfBusy;
        element('goat').disabled = data.sqfBusy;
        element('toilet').disabled = data.sqfBusy;
        element('mass_shikra').disabled = data.sqfBusy;
        element('mass_gryphon').disabled = data.sqfBusy;
        element('mass_hunter').disabled = data.sqfBusy;
        element('mass_stop').disabled = data.sqfBusy;
        element('mass_goat').disabled = data.sqfBusy;
        element('mass_toilet').disabled = data.sqfBusy;
        element('slammer').disabled = data.sqfBusy;
        element('kuma').disabled = data.sqfBusy;
        element('varsuk').disabled = data.sqfBusy;
        element('rhino').disabled = data.sqfBusy;
        element('t100').disabled = data.sqfBusy;
        element('hangar2').disabled = data.sqfBusy;
        element('tenthangar').disabled = data.sqfBusy;
        element('hangarf').disabled = data.sqfBusy;
        element('airport_hangar').disabled = data.sqfBusy;
        element('scorcher').disabled = data.sqfBusy;
        element('sandstorm').disabled = data.sqfBusy;
        element('zamakmrl').disabled = data.sqfBusy;
        element('mortar').disabled = data.sqfBusy;
        element('wipeout').disabled = data.sqfBusy;
        element('neophron').disabled = data.sqfBusy;
        element('kajman').disabled = data.sqfBusy;
        element('taru').disabled = data.sqfBusy;
        element('ghosthawk').disabled = data.sqfBusy;
        element('orca').disabled = data.sqfBusy;
        element('ifrit').disabled = data.sqfBusy;
        element('kamaz').disabled = data.sqfBusy;
        element('speedboat').disabled = data.sqfBusy;
        element('assaultboat').disabled = data.sqfBusy;
        element('sdv').disabled = data.sqfBusy;
        break;
      case 'journal':
        clearJournal();
        data.lines.forEach(append);
        break;
      case 'line':
        append(data.line);
        break;
      case 'micro-telemetry':
        element('micro-telemetry').textContent = data.text;
        break;
      case 'esp':
        if (data.settings) {
          espToggles.forEach((key) => { element(`esp-${key}`).checked = data.settings[key]; });
          percentKeys.forEach((key) => {
            element(`esp-${key}`).value = data.settings[key] ?? 100;
            element(`value-${key}`).textContent = `${element(`esp-${key}`).value}%`;
          });
          element('esp-aim_module').value = data.settings.aim_module ?? 4;
          element('esp-range').value = data.settings.range;
          element('esp-color').value = data.settings.color;
        }
        espFields.disabled = false;
        espStatus.dataset.error = data.error;
        espStatus.textContent = data.message;
        break;
    }
  });

  element('session-form').addEventListener('submit', (event) => {
    event.preventDefault();
    bridge.postMessage('start:0');
  });
  element('diagnostic').addEventListener('click', () => bridge.postMessage('diagnostic'));
  element('stop').addEventListener('click', () => bridge.postMessage('stop'));
  element('sqf').addEventListener('click', () => bridge.postMessage('sqf'));
  element('native-hen').addEventListener('click', () => {
    const count = element('hen-count');
    const perTick = element('hen-per-tick');
    for (const input of [count, perTick]) {
      input.setCustomValidity('');
      if (!input.value || !input.reportValidity()) {
        if (!input.value) {
          input.setCustomValidity('Введите положительное целое число');
          input.reportValidity();
          input.setCustomValidity('');
        }
        return;
      }
    }
    if (Number(perTick.value) > Number(count.value)) {
      perTick.setCustomValidity('Количество за тик не может превышать общее количество');
      perTick.reportValidity();
      perTick.setCustomValidity('');
      return;
    }
    bridge.postMessage(`native-hen:${count.value}:${perTick.value}`);
  });
  element('micro-load').addEventListener('input', () => {
    element('micro-load-value').textContent = `${element('micro-load').value}%`;
  });
  element('micro-load').addEventListener('change', () => {
    if (!element('micro-oscillation-stop').disabled) bridge.postMessage(`micro-oscillation-load:${element('micro-load').value}`);
  });
  element('micro-oscillation-start').addEventListener('click', () => bridge.postMessage(`micro-oscillation-start:${element('micro-load').value}`));
  element('micro-oscillation-stop').addEventListener('click', () => bridge.postMessage('micro-oscillation-stop'));
  element('probe-marker').addEventListener('click', () => bridge.postMessage('probe-marker'));
  element('run-custom-sqf').addEventListener('click', () => {
    const source = element('custom-sqf').value;
    if (source.trim()) bridge.postMessage(`custom-sqf:${source}`);
  });
  element('hint-all').addEventListener('click', () => {
    const message = element('hint-message').value.trim();
    if (message) bridge.postMessage(`hint-all:${message}`);
  });
  element('code4-price-probe').addEventListener('click', () => bridge.postMessage('code4-price-probe'));
  element('ru2-server-probe').addEventListener('click', () => bridge.postMessage('ru2-server-probe'));
  element('tank-shell').addEventListener('click', () => bridge.postMessage('tank-shell'));
  element('infinite-ammo').addEventListener('click', () => bridge.postMessage('infinite-ammo'));
  element('shikra').addEventListener('click', () => bridge.postMessage('shikra'));
  element('xian').addEventListener('click', () => bridge.postMessage('xian'));
  element('gryphon').addEventListener('click', () => bridge.postMessage('gryphon'));
  element('hunter').addEventListener('click', () => bridge.postMessage('hunter'));
  element('offroad').addEventListener('click', () => bridge.postMessage('offroad'));
  element('quadbike').addEventListener('click', () => bridge.postMessage('quadbike'));
  element('goat').addEventListener('click', () => bridge.postMessage(`spawn-count:goat:${Math.min(100, Math.max(1, Number(element('spawn-count').value) || 1))}`));
  element('toilet').addEventListener('click', () => bridge.postMessage(`spawn-count:toilet:${Math.min(100, Math.max(1, Number(element('spawn-count').value) || 1))}`));
  element('mass_shikra').addEventListener('click', () => bridge.postMessage('mass_shikra'));
  element('mass_gryphon').addEventListener('click', () => bridge.postMessage('mass_gryphon'));
  element('mass_hunter').addEventListener('click', () => bridge.postMessage('mass_hunter'));
  element('mass_stop').addEventListener('click', () => bridge.postMessage('mass_stop'));
  element('mass_goat').addEventListener('click', () => bridge.postMessage('mass_goat'));
  element('mass_toilet').addEventListener('click', () => bridge.postMessage('mass_toilet'));
  element('slammer').addEventListener('click', () => bridge.postMessage('slammer'));
  element('kuma').addEventListener('click', () => bridge.postMessage('kuma'));
  element('varsuk').addEventListener('click', () => bridge.postMessage('varsuk'));
  element('rhino').addEventListener('click', () => bridge.postMessage('rhino'));
  element('t100').addEventListener('click', () => bridge.postMessage('t100'));
  element('hangar2').addEventListener('click', () => bridge.postMessage('hangar2'));
  element('tenthangar').addEventListener('click', () => bridge.postMessage('tenthangar'));
  element('hangarf').addEventListener('click', () => bridge.postMessage('hangarf'));
  element('airport_hangar').addEventListener('click', () => bridge.postMessage('airport_hangar'));
  element('scorcher').addEventListener('click', () => bridge.postMessage('scorcher'));
  element('sandstorm').addEventListener('click', () => bridge.postMessage('sandstorm'));
  element('zamakmrl').addEventListener('click', () => bridge.postMessage('zamakmrl'));
  element('mortar').addEventListener('click', () => bridge.postMessage('mortar'));
  element('wipeout').addEventListener('click', () => bridge.postMessage('wipeout'));
  element('neophron').addEventListener('click', () => bridge.postMessage('neophron'));
  element('kajman').addEventListener('click', () => bridge.postMessage('kajman'));
  element('taru').addEventListener('click', () => bridge.postMessage('taru'));
  element('ghosthawk').addEventListener('click', () => bridge.postMessage('ghosthawk'));
  element('orca').addEventListener('click', () => bridge.postMessage('orca'));
  element('ifrit').addEventListener('click', () => bridge.postMessage('ifrit'));
  element('kamaz').addEventListener('click', () => bridge.postMessage('kamaz'));
  element('speedboat').addEventListener('click', () => bridge.postMessage('speedboat'));
  element('assaultboat').addEventListener('click', () => bridge.postMessage('assaultboat'));
  element('sdv').addEventListener('click', () => bridge.postMessage('sdv'));
  element('esp-form').addEventListener('submit', (event) => {
    event.preventDefault();
    espFields.disabled = true;
    espStatus.textContent = 'Saving…';
    const settings = Object.fromEntries(espToggles.map((key) => [key, element(`esp-${key}`).checked]));
    percentKeys.forEach((key) => { settings[key] = Number(element(`esp-${key}`).value); });
    settings.aim_module = Number(element('esp-aim_module').value);
    settings.range = element('esp-range').valueAsNumber;
    settings.color = element('esp-color').value;
    bridge.postMessage(`esp:${JSON.stringify(settings)}`);
  });
  bridge.postMessage('ready');
})();
