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
  const espToggles = ['enabled', 'boxes', 'labels', 'distances', 'missiles', 'shells', 'bullets', 'guide_enabled', 'show_players', 'show_vehicles', 'show_weapons', 'show_teammates', 'show_civilians', 'show_unknown','show_planes','show_helicopters','show_tanks','show_armor','show_cars','show_motorcycles','show_boats','show_submarines','show_parachutes','show_other_vehicles'];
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
        break;
      case 'journal':
        clearJournal();
        data.lines.forEach(append);
        break;
      case 'line':
        append(data.line);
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
