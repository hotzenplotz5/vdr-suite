'use strict';

(function (global) {
  let installed = false;

  function install() {
    if (installed) return true;
    if (typeof createEpgEventDetailCard !== 'function') return false;

    const renderer = global.VdrSuiteEpgMetadataDetail;
    if (!renderer || typeof renderer.enhance !== 'function') return false;

    const originalCreateEpgEventDetailCard = createEpgEventDetailCard;
    createEpgEventDetailCard = function (event, channel) {
      const detail = originalCreateEpgEventDetailCard(event, channel);
      renderer.enhance(detail, event, channel);
      return detail;
    };

    installed = true;
    document.documentElement.dataset.epgMetadataDetailHook = 'true';
    return true;
  }

  // The metadata renderer precedes this hook in the production bundle.
  // app.js is available no later than the shell's DOMContentLoaded event.
  if (!install() && document.readyState === 'loading') {
    document.addEventListener('DOMContentLoaded', install, {once: true});
  }
  global.VdrSuiteEpgMetadataDetailHook = Object.freeze({
    installed: function () { return installed; }
  });
}(window));
