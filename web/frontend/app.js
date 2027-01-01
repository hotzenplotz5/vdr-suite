

const statusElement = document.getElementById('status');
const backendsElement = document.getElementById('backends');
const detailMetaElement = document.getElementById('detail-meta');
const detailDataElement = document.getElementById('detail-data');
const refreshDetailButton = document.getElementById('refresh-detail');
let selectedBackendId = '';
let selectedBackend = null;
let selectedModule = 'overview';
let mediaImportCapabilityEpoch = 0;
let mediaImportKnownBackendId = '';
let mediaToolsHomeAllowedBackendId = '';
const mediaImportTab = document.querySelector('.module-tab[data-module="media-import"]');
const imageGalleryTab = document.querySelector('.module-tab[data-module="image-gallery"]');
// Weather details are opened from the header and Home rail, not a navigation tab.
let weatherOwner=null,weatherEpoch=0,weatherEnabled=false;
function resetWeatherVisibility(){
  ++weatherEpoch;
  if(weatherOwner)weatherOwner.dispose();
  weatherOwner=null;
  weatherEnabled=false;
}
function renderWeather(){
  if(!weatherOwner)return;
  weatherOwner.setView(selectedModule==='overview',selectedModule==='weather'?detailDataElement:null);
}
function refreshWeatherVisibility(backendId){
  const factory=window.VdrSuitePublicV1Client;
  if(!factory||!browserSessionFrontendActive||!backendId)return;
  if(weatherOwner&&weatherOwner.backendId===backendId){weatherOwner.refresh();return;}
  const epoch=++weatherEpoch;
  const api=factory.createClient({baseUrl:window.location.origin+(window.VdrSuitePublicUrl?window.VdrSuitePublicUrl.basePath:''),credentials:'same-origin'});
  const current=()=>epoch===weatherEpoch&&backendId===selectedBackendId&&browserSessionFrontendActive;
  api.getWeatherForecast({backendId,cache:'no-store'}).catch(error=>{
    if(error.status===503)return {backendId,enabled:true,providerAvailable:false};
    throw error;
  }).then(async data=>{
    if(!current()||!data||data.backendId!==backendId||data.enabled!==true)return;
    if(!window.VdrSuiteWeather)await window.VdrSuiteDeferredFrontendRuntimes.loadWeather();
    if(!current()||!window.VdrSuiteWeather)return;
    weatherOwner=window.VdrSuiteWeather.mount({
      api,backendId,initial:data,locale:document.documentElement.lang,
      header:document.querySelector('[data-weather-header]'),
      rail:document.querySelector('[data-home-zone="weather"]'),
      createSource:musicChangeSource,open:()=>selectModule('weather'),
      onEnabled:enabled=>{
        if(!current())return;
        weatherEnabled=enabled;
        if(!enabled&&selectedModule==='weather')selectModule('overview');
      }
    });
    weatherEnabled=data.providerAvailable===true;
    renderWeather();
  }).catch(()=>{});
}
if(typeof window.addEventListener==='function')window.addEventListener('vdr-suite:weather-activation-changed',event=>{
  if(event.detail&&event.detail.backendId===selectedBackendId)refreshWeatherVisibility(selectedBackendId);
});
const musicTab = document.querySelector('.module-tab[data-module="music"]');
let musicMount=null,musicEpoch=0,musicBackend='',musicClient=null,musicFeatures=null,musicHome=null,musicBrowserOwner=null,musicHomeSample={items:null,revision:null};
function clearMusicHome(){
  if(musicHome)musicHome.dispose();
  musicHome=null;
}
function musicChangeSource(){
  const client=window.VdrSuiteClientApi;
  return client&&typeof client.createClientLiveUpdateSource==='function'?client.createClientLiveUpdateSource():null;
}
function musicViewOptions(){
  return {
    api:musicClient,backendId:selectedBackendId,locale:document.documentElement.lang,providerFeatures:musicFeatures,
    createSource:musicChangeSource,
    mutationHeaders:()=>{
      const session=window.VdrSuiteBrowserSession;
      return session&&typeof session.csrfHeaders==='function'?session.csrfHeaders():{};
    },
    onRevoked:()=>{resetMusicVisibility();selectModule('overview');}
  };
}
function ensureMusicBrowserOwner(options){
  if(musicBrowserOwner)return musicBrowserOwner;
  const playerHost=document.querySelector('[data-music-playback-host]');
  if(playerHost&&musicFeatures&&musicFeatures.independentAudio===true)
    musicBrowserOwner=window.VdrSuiteMusic.createBrowserOwner(playerHost,{
      ...options,persistent:true,openMusic:()=>selectModule('music'),
      onHistoryChanged:()=>{if(musicHome&&musicBackend===selectedBackendId)musicHome.refreshHistory();}
    });
  return musicBrowserOwner;
}
function renderMusicHome(){
  if(!browserSessionFrontendActive||selectedModule!=='overview'||musicBackend!==selectedBackendId||!musicClient||!musicFeatures||musicFeatures.catalog!==true){clearMusicHome();return;}
  if(musicHome)return;
  const host=document.querySelector('[data-home-zone="music"]');
  if(!host)return;
  const backendId=selectedBackendId;
  musicHome=window.VdrSuiteMusic.mountHome(host,{
    api:musicClient,backendId,locale:document.documentElement.lang,providerFeatures:musicFeatures,createSource:musicChangeSource,sampleState:musicHomeSample,
    open(kind,item,action){
      if(selectedModule!=='overview'||selectedBackendId!==backendId||musicBackend!==backendId)return;
      // Playback is a different action from navigation. The same persistent
      // owner can start directly from Home, including the first local track
      // of this browser session; the full view is not required.
      if(action==='local'&&item&&['albums','playlists','favorites','tracks'].includes(kind)){
        const owner=ensureMusicBrowserOwner(musicViewOptions());
        if(owner&&owner.enabled){
          owner.setExpanded(false);
          owner.play(kind==='favorites'?'tracks':kind,item,false);
          return;
        }
      }
      selectModule('music');
      if(selectedModule==='music'&&musicMount)musicMount.openHome(kind,item,action);
    },
    onRevoked:()=>resetMusicVisibility()
  });
}
function disposeMusic() {
  if(musicMount) musicMount.dispose();
  musicMount=null;
  if(musicBrowserOwner)musicBrowserOwner.setExpanded(false);
}
function resetMusicVisibility() {
  ++musicEpoch;musicBackend='';musicClient=null;musicFeatures=null;musicHomeSample={items:null,revision:null};clearMusicHome();disposeMusic();
  if(musicBrowserOwner){musicBrowserOwner.dispose();musicBrowserOwner=null;}
  if(musicTab) {musicTab.hidden=true;musicTab.disabled=true;}
}
function refreshMusicVisibility(backendId) {
  const factory=window.VdrSuitePublicV1Client;
  if(!musicTab||!factory||!browserSessionFrontendActive||!backendId) return;
  const epoch=++musicEpoch;
  // Native audio.src does not pass through fetch; include the existing public
  // URL base explicitly so HTTPS proxy cookie paths and media URLs agree.
  const publicUrl=window.VdrSuitePublicUrl;
  const api=factory.createClient({baseUrl:window.location.origin+(publicUrl?publicUrl.basePath:''),credentials:'same-origin'});
  const current=()=>epoch===musicEpoch&&backendId===selectedBackendId&&browserSessionFrontendActive;
  api.getMusicCapabilities({backendId,cache:'no-store'}).then(async data=>{
    if(!current()) return;
    if(data.enabled===true&&!window.VdrSuiteMusic)
      await window.VdrSuiteDeferredFrontendRuntimes.loadMusic();
    if(!current()) return;
    if(data.enabled===true&&window.VdrSuiteMusic) {
      if(musicBrowserOwner&&(!data.providerFeatures||data.providerFeatures.independentAudio!==true)){
        disposeMusic();musicBrowserOwner.dispose();musicBrowserOwner=null;
      }
      musicBackend=backendId;musicClient=api;musicFeatures=data.providerFeatures;musicTab.hidden=false;musicTab.disabled=false;
      if(selectedModule==='music') renderSelectedModule(currentSnapshot);
      else renderMusicHome();
    } else {
      resetMusicVisibility();
      if(selectedModule==='music') selectModule('overview');
    }
  }).catch(error=>{
    if(current()&&[401,403,404].includes(error.status)) {
      resetMusicVisibility();
      if(selectedModule==='music') selectModule('overview');
    }
  });
}
if(typeof window.addEventListener==='function') window.addEventListener('vdr-suite:music-activation-changed',event=>{
  if(event.detail&&event.detail.backendId===selectedBackendId) refreshMusicVisibility(selectedBackendId);
});
const iptvTab=document.querySelector('.module-tab[data-module="iptv"]');
const onlineVodTab=document.querySelector('.module-tab[data-module="online-videothek"]');
let iptvMount=null,iptvSettings=null,iptvEpoch=0,iptvClient=null,iptvBackend='';
let iptvNeedsSetup = false;
let iptvSetupBackend = '';
function renderIptvHome() {
  const host = document.querySelector('[data-home-zone="additional-sections"]');
  if (!host) return;
  let card = host.querySelector('[data-home-iptv]');
  if (!browserSessionFrontendActive || selectedModule !== 'overview' ||
      !iptvClient || iptvBackend !== selectedBackendId || !iptvTab || iptvTab.hidden) {
    if (card) {card.guideOwner?.abort();card.remove();}
    return;
  }
  if (!card) {
    card = document.createElement('section');
    card.className = 'home-media-tools-shortcut';
    card.setAttribute('data-home-iptv', '');
    const open = document.createElement('button');
    open.type = 'button';
    open.className = 'home-media-tools-open';
    open.addEventListener('click', () => {
      if (!iptvClient || iptvBackend !== selectedBackendId || selectedModule !== 'overview') return;
      if (!iptvNeedsSetup) return selectModule('iptv');
      settingsCategory = 'addons';
      iptvSetupBackend = selectedBackendId;
      selectModule('settings');
    });
    card.appendChild(open);
    host.appendChild(card);
  }
  if(iptvNeedsSetup||card.favoriteClient!==iptvClient){
    card.guideOwner?.abort();
    card.favoriteClient=null;
    card.querySelector('.iptv-home-favorites')?.remove();
  }
  if(!iptvNeedsSetup&&window.VdrSuiteIptv?.homeFavorites&&card.favoriteClient!==iptvClient){
    const api=iptvClient,backendId=iptvBackend;
    card.favoriteClient=api;
    card.guideOwner=new AbortController();
    const host=document.createElement('div');
    host.className='iptv-home-favorites';
    card.appendChild(host);
    const current=()=>browserSessionFrontendActive&&selectedModule==='overview'&&
      api===iptvClient&&backendId===selectedBackendId&&!iptvTab.hidden;
    const onFavorites=()=>{if(current())card.querySelector('button').textContent='IPTV-Favoriten';};
    window.VdrSuiteIptv.homeFavorites(host,{api,backendId,current,onFavorites,signal:card.guideOwner.signal},favorite=>{
      if(!current())return;
      iptvTab.initialFavorite=favorite;
      selectModule('iptv');
    });
  }
  card.querySelector('button').textContent = iptvNeedsSetup ? 'IPTV einrichten' :
    card.querySelector('.iptv-home-tile') ? 'IPTV-Favoriten' : 'IPTV';
}
function disposeIptv() {if(iptvMount)iptvMount.dispose();iptvMount=null;}
function disposeIptvSettings(){if(iptvSettings)iptvSettings.dispose();iptvSettings=null;}
function resetIptvVisibility(){
  ++iptvEpoch;disposeIptv();disposeIptvSettings();iptvClient=null;iptvBackend='';
  for(const tab of [iptvTab,onlineVodTab])if(tab){tab.hidden=true;tab.disabled=true;}
  iptvSetupBackend='';renderIptvHome();
}
function refreshIptvVisibility(backendId){
  const factory=window.VdrSuitePublicV1Client;
  if(!iptvTab||!factory||!browserSessionFrontendActive||!backendId)return;
  const epoch=++iptvEpoch,api=factory.createClient({baseUrl:window.location.origin+(window.VdrSuitePublicUrl?window.VdrSuitePublicUrl.basePath:''),credentials:'same-origin'});
  const current=()=>epoch===iptvEpoch&&backendId===selectedBackendId&&browserSessionFrontendActive;
  api.getIptvLibrary({backendId,cache:'no-store'}).then(async data=>{
    if(!current()||data.backendId!==backendId)return;
    if(data.enabled!==true){
      disposeIptv();iptvClient=null;iptvBackend='';for(const tab of [iptvTab,onlineVodTab])if(tab){tab.hidden=true;tab.disabled=true;}renderIptvHome();
      if(selectedModule==='iptv'||selectedModule==='online-videothek')selectModule('overview');return;
    }
    if(!window.VdrSuiteIptv)await window.VdrSuiteDeferredFrontendRuntimes.loadIptv();
    if(!current()||!window.VdrSuiteIptv)return;
    const recordingsTab = document.querySelector('#module-nav .module-tab[data-module="recordings2"]');
    if (recordingsTab && iptvTab.parentNode === recordingsTab.parentNode && iptvTab.nextElementSibling !== recordingsTab)
      recordingsTab.parentNode.insertBefore(iptvTab, recordingsTab);
    iptvClient=api;iptvBackend=backendId;
    for(const tab of [iptvTab,onlineVodTab])if(tab){tab.hidden=false;tab.disabled=false;}
    iptvNeedsSetup=Array.isArray(data.sources)&&data.sources.length===0;
    renderIptvHome();
    if(selectedModule==='iptv'||selectedModule==='online-videothek')renderSelectedModule(currentSnapshot);
  }).catch(error=>{
    if(current()&&[401,403,404].includes(error.status)){
      disposeIptv();iptvClient=null;iptvBackend='';for(const tab of [iptvTab,onlineVodTab])if(tab){tab.hidden=true;tab.disabled=true;}renderIptvHome();
      if(selectedModule==='iptv'||selectedModule==='online-videothek')selectModule('overview');
    }
  });
}
if(typeof window.addEventListener==='function')window.addEventListener('vdr-suite:iptv-activation-changed',event=>{
  if(event.detail&&event.detail.backendId===selectedBackendId)refreshIptvVisibility(selectedBackendId);
});
let imageGalleryMount = null, imageGalleryEpoch = 0, imageGalleryBackend = '';
let imageGalleryHome = null, imageGalleryInitialPhoto = null;
function disposeImageGallery() {
  if (imageGalleryMount) imageGalleryMount.dispose();
  imageGalleryMount = null;
}
function clearImageGalleryHome() {
  if (imageGalleryHome) imageGalleryHome.dispose();
  imageGalleryHome = null;
}
function renderImageGalleryHome() {
  const gallery = window.VdrSuiteImageGallery;
  if (!browserSessionFrontendActive || selectedModule !== 'overview' ||
      !imageGalleryBackend || imageGalleryBackend !== selectedBackendId || !gallery) {
    clearImageGalleryHome();
    return;
  }
  if (imageGalleryHome) return;
  const host = document.querySelector('[data-home-zone="image-gallery"]');
  if (!host) return;
  const backendId = selectedBackendId;
  imageGalleryHome = gallery.mountHome(host,gallery.adapterFor(backendId),{
    locale:document.documentElement.lang,
    open(photo) {
      if (selectedModule !== 'overview' || backendId !== selectedBackendId ||
          imageGalleryBackend !== backendId) return;
      imageGalleryInitialPhoto = photo || null;
      selectModule('image-gallery');
    }
  });
}
function resetImageGalleryVisibility() {
  ++imageGalleryEpoch;
  imageGalleryBackend='';
  imageGalleryInitialPhoto=null;
  clearImageGalleryHome();
  disposeImageGallery();
  if (imageGalleryTab) {imageGalleryTab.hidden=true;imageGalleryTab.disabled=true;}
}
function refreshImageGalleryVisibility(backendId) {
  const factory=window.VdrSuitePublicV1Client;
  if (!imageGalleryTab || !factory || !browserSessionFrontendActive || !backendId) return;
  const epoch=++imageGalleryEpoch;
  const api=factory.createClient({baseUrl:window.location.origin,credentials:'same-origin'});
  api.getImageGalleryLibrary({backendId,cache:'no-store'}).then(async data=>{
    if (epoch!==imageGalleryEpoch || backendId!==selectedBackendId || !browserSessionFrontendActive) return;
    if (data.enabled===true && !window.VdrSuiteImageGallery) {
      try { await window.VdrSuiteDeferredFrontendRuntimes.loadImageGallery(); }
      catch (_) { data.enabled=false; }
    }
    if (epoch!==imageGalleryEpoch || backendId!==selectedBackendId || !browserSessionFrontendActive) return;
    imageGalleryBackend=data.enabled===true && window.VdrSuiteImageGallery ? backendId : '';
    imageGalleryTab.hidden=!imageGalleryBackend;
    imageGalleryTab.disabled=!imageGalleryBackend;
    renderImageGalleryHome();
    if (!imageGalleryBackend && selectedModule==='image-gallery') selectModule('overview');
  }).catch(error=>{
    if (epoch!==imageGalleryEpoch || backendId!==selectedBackendId) return;
    if ([401,403,404].includes(error.status)) {
      resetImageGalleryVisibility();
      if (selectedModule==='image-gallery') selectModule('overview');
    }
  });
}
if (typeof window.addEventListener==='function') {
  window.addEventListener('vdr-suite:image-gallery-activation-changed',event=>{
    if (event.detail && event.detail.backendId===selectedBackendId) {
      clearImageGalleryHome();
      refreshImageGalleryVisibility(selectedBackendId);
    }
  });
}

// Keep the live tab order independent of addon activation and delayed capability
// responses. The shipped HTML already has the correct order; an addon or older
// shell DOM may still have moved the tab by the time it becomes available.
function placeMediaImportTab() {
  const nav = document.getElementById('module-nav');
  const recordingsTab = nav && nav.querySelector('.module-tab[data-module="recordings2"]');
  if (!nav || !recordingsTab || !mediaImportTab ||
      recordingsTab.parentNode !== nav || mediaImportTab.parentNode !== nav) return;
  if (recordingsTab.nextElementSibling !== mediaImportTab)
    nav.insertBefore(mediaImportTab, recordingsTab.nextElementSibling);
}
placeMediaImportTab();
function placeImageGalleryTab() {
  const nav = document.getElementById('module-nav');
  const search = nav && nav.querySelector('.module-tab[data-module="searchtimers"]');
  if (!search || !imageGalleryTab || imageGalleryTab.parentNode !== nav) return;
  const anchor = musicTab && musicTab.parentNode === nav ? musicTab : search;
  if (anchor !== search && search.nextElementSibling !== anchor)
    nav.insertBefore(anchor, search.nextElementSibling);
  if (anchor.nextElementSibling !== imageGalleryTab)
    nav.insertBefore(imageGalleryTab, anchor.nextElementSibling);
}
placeImageGalleryTab();

function mediaImportModule() {
  return frontendPlatformModule('media-import', window.VdrSuiteMediaImport);
}

// A Home shortcut to the existing module; never a second import owner.
// Installation/configuration alone do not imply an executable capability.
function renderMediaToolsHomeShortcut() {
  const host = document.querySelector('[data-home-zone="additional-sections"]');
  if (!host) return;
  let shortcut = host.querySelector('[data-home-media-tools]');
  const visible = browserSessionFrontendActive &&
    selectedModule === 'overview' && selectedBackendId &&
    mediaToolsHomeAllowedBackendId === selectedBackendId &&
    mediaImportTab && !mediaImportTab.hidden && !mediaImportTab.disabled;
  if (!visible) {
    if (shortcut) shortcut.remove();
    return;
  }
  if (shortcut) return;
  shortcut = document.createElement('section');
  shortcut.setAttribute('data-home-media-tools', '');
  shortcut.className = 'home-media-tools-shortcut';
  const open = document.createElement('button');
  open.type = 'button';
  open.className = 'home-media-tools-open';
  open.textContent = 'Media Tools';
  open.addEventListener('click', function () {
    if (selectedModule === 'overview' && selectedBackendId)
      selectModule('media-import');
  });
  shortcut.appendChild(open);
  host.appendChild(shortcut);
}

function resetMediaImportVisibility(clearSession) {
  ++mediaImportCapabilityEpoch;
  if (clearSession) {
    mediaImportKnownBackendId = '';
    mediaToolsHomeAllowedBackendId = '';
  }
  if (mediaImportTab) {
    mediaImportTab.hidden = true;
    mediaImportTab.disabled = true;
    mediaImportTab.title = '';
  }
  renderMediaToolsHomeShortcut();
  const moduleApi = mediaImportModule();
  if (moduleApi) {
    if (clearSession && typeof moduleApi.clearSession === 'function') {
      moduleApi.clearSession();
    } else if (typeof moduleApi.deactivate === 'function') {
      moduleApi.deactivate();
    }
  }
}

function refreshMediaImportVisibility(backendId) {
  if (!browserSessionFrontendActive || !backendId)
    return Promise.resolve(false);
  const epoch = ++mediaImportCapabilityEpoch;
  const moduleApi = mediaImportModule();
  if (!mediaImportTab || !moduleApi ||
      typeof moduleApi.checkCapability !== 'function')
    return Promise.resolve(false);

  // The capability describes whether an action is possible NOW; it is not a
  // package presence check. The Core observation also carries explicit disable
  // for authorized non-admins. Read existing admin status when permitted;
  // transient read failures are never speculative evidence of uninstall.
  const addon = window.VdrSuiteAddonSettings;
  const capability = Promise.resolve().then(function () {
    return typeof moduleApi.readCapabilityState === 'function'
      ? moduleApi.readCapabilityState(backendId)
      : moduleApi.checkCapability(backendId);
  }).then(function (state) {
    return {
      available: state === true || Boolean(state && state.available === true),
      explicitlyDisabled: Boolean(state && state.explicitlyDisabled === true)
    };
  }, function (error) {
    return {error: error};
  });
  const activation = addon && typeof addon.readActivationState === 'function'
    ? Promise.resolve().then(function () {
      return addon.readActivationState(backendId);
    }).then(function (status) {
      return {status: status};
    }, function () {
      return {status: null};
    }) : Promise.resolve({status: null});

  return Promise.all([capability, activation]).then(function (observations) {
    if (epoch !== mediaImportCapabilityEpoch ||
        selectedBackendId !== backendId || !browserSessionFrontendActive)
      return false;
    const cap = observations[0];
    const status = observations[1].status;
    if (cap.error && (cap.error.status === 401 || cap.error.status === 403)) {
      mediaImportKnownBackendId = '';
      mediaToolsHomeAllowedBackendId = '';
      mediaImportTab.hidden = true;
      mediaImportTab.disabled = true;
      mediaImportTab.title = '';
      if (selectedModule === 'media-import') selectModule('overview');
      renderMediaToolsHomeShortcut();
      return false;
    }

    const available = cap.available === true;
    // An explicit, intact local package observation may hide the navigation;
    // loss of an Agent lease is NOT evidence that a package was removed.
    const absent = status && status.installationState === 'absent' && !available;
    const activationKnown = status &&
      typeof status.desiredEnabled === 'boolean';
    const explicitlyDisabled = cap.explicitlyDisabled === true ||
      (activationKnown && status.desiredEnabled === false &&
       status.activatedByInstall !== true);
    if (absent || explicitlyDisabled) {
      mediaImportKnownBackendId = '';
      mediaToolsHomeAllowedBackendId = '';
      mediaImportTab.hidden = true;
      mediaImportTab.disabled = true;
      mediaImportTab.title = '';
      if (selectedModule === 'media-import') selectModule('overview');
      renderMediaToolsHomeShortcut();
      return false;
    }

    // Otherwise keep the read-only view navigable, including a fresh login
    // when the Agent is offline. Real writes remain Core-authorized.
    mediaImportKnownBackendId = backendId;
    placeMediaImportTab();
    mediaImportTab.hidden = false;
    mediaImportTab.disabled = false;
    mediaImportTab.title = available ? '' :
      'Media Tools ist installiert oder der Paketstatus ist ungeklärt. ' +
      'Aktivierung und Agent-Status in den Einstellungen prüfen.';

    // Explicit disable was handled above; temporary worker failures must
    // not hide a configured active module. Settings remain independent.
    const enabledByAdmin = activationKnown &&
      (status.desiredEnabled === true || status.activatedByInstall === true);
    if (activationKnown)
      mediaToolsHomeAllowedBackendId = enabledByAdmin ? backendId : '';
    else if (available)
      mediaToolsHomeAllowedBackendId = backendId;
    else
      mediaToolsHomeAllowedBackendId = '';
    renderMediaToolsHomeShortcut();
    return true;
  });
}
// The settings card already owns the authenticated admin mutation. Refresh
// the existing navigation once after that mutation; no polling or second
// activation state store.
if (typeof window.addEventListener === 'function') {
  window.addEventListener('vdr-suite:media-tools-activation-changed',
    function (event) {
      const backendId = event && event.detail && event.detail.backendId;
      if (backendId && backendId === selectedBackendId &&
          browserSessionFrontendActive)
        refreshMediaImportVisibility(backendId);
    });
}

let homeResumeBackendId = '';
let currentSnapshot = null;
let backendDetailSequence = 0;
let currentChannels = null;
let currentEvents = null;
let currentTimers = null;
let currentTimersBackendId = '';
let timerLoadSequence = 0;
let timerReadInFlight = null;
let timerReadPending = false;
let currentTimerConflicts = null;
let currentSearchTimers = null;
let epgChannelOffset = 0;
let epgTimelineMode = 'time';
let epgWarmCacheInFlight = false;
let epgWarmCacheLastStartedAt = 0;
let epgWarmCacheLastBackendId = '';
let epgWarmCacheStatus = 'EPG-Cache wird vom Daemon im Hintergrund vorbereitet.';
let epgLoadedBackendId = '';
let epgTimelineRead = null;
let epgTimelinePendingDomains = new Set();
let epgTimelinePreserveSidebar = false;
let epgTimeAxisMode = 'horizontal';
let epgTimeWindowPageOffset = 0;
let epgProgramView = 'horizontal';
let selectedEpgDetail = null;
let epgSuppressClickUntil = 0;

function frontendI18n() {
  if (window.VdrSuitePlatform &&
      typeof window.VdrSuitePlatform.getI18n === 'function') {
    const i18n = window.VdrSuitePlatform.getI18n();
    if (i18n) {
      return i18n;
    }
  }

  return window.VdrSuiteI18n || null;
}

function frontendTranslate(key, fallback, parameters) {
  const i18n = frontendI18n();

  if (!i18n || typeof i18n.t !== 'function') {
    return String(fallback || key || '');
  }

  return i18n.t(key, parameters || {}, fallback);
}

function configurePlatformRuntimeContextBoundary() {
  if (!window.VdrSuitePlatform ||
      typeof window.VdrSuitePlatform.configureRuntimeContext !== 'function') {
    return;
  }

  window.VdrSuitePlatform.configureRuntimeContext({
    clientApi: window.VdrSuiteClientApi || null,
    i18n: window.VdrSuiteI18n || null,
    mountTarget: detailDataElement,
    mountTargets: {
      detail: detailDataElement,
      channels: detailDataElement,
      recordings: detailDataElement,
      timers: detailDataElement,
      searchtimers: detailDataElement,
      epg: detailDataElement,
      channelsort: detailDataElement
    },
    getSelectedBackendId: selectedEpgBackendId,
    getSelectedModule: function() {
      return selectedModule;
    }
  });
}

function frontendPlatformClientApi() {
  if (window.VdrSuitePlatform &&
      typeof window.VdrSuitePlatform.getClientApi === 'function') {
    const clientApi = window.VdrSuitePlatform.getClientApi();
    if (clientApi) {
      return clientApi;
    }
  }

  return window.VdrSuiteClientApi || null;
}

function frontendPlatformModule(name, legacyApi) {
  if (window.VdrSuitePlatform &&
      typeof window.VdrSuitePlatform.getModule === 'function') {
    const moduleApi = window.VdrSuitePlatform.getModule(name);
    if (moduleApi) {
      return moduleApi;
    }
  }

  return legacyApi || null;
}

function frontendPlatformMountTarget(name, fallback) {
  if (window.VdrSuitePlatform &&
      typeof window.VdrSuitePlatform.getMountTarget === 'function') {
    const mountTarget = window.VdrSuitePlatform.getMountTarget(name);
    if (mountTarget) {
      return mountTarget;
    }
  }

  return fallback || null;
}

function configureChannelBrowserContextBoundary() {
  const channelBrowser = frontendPlatformModule('channels', window.VdrSuiteChannelBrowser);

  if (!channelBrowser ||
      typeof channelBrowser.configureContext !== 'function') {
    return;
  }

  channelBrowser.configureContext({
    detailDataElement: frontendPlatformMountTarget('channels', detailDataElement)
  });
}

function renderChannelsThroughModule(data) {
  configureChannelBrowserContextBoundary();

  const channelBrowser = frontendPlatformModule('channels', window.VdrSuiteChannelBrowser);

  if (!channelBrowser || typeof channelBrowser.renderList !== 'function') {
    throw new Error('Channel browser module render API is not available');
  }

  return channelBrowser.renderList(data);
}

configureChannelBrowserContextBoundary();
configurePlatformRuntimeContextBoundary();

const EPG_TIMELINE_VISIBLE_SECONDS = 24 * 60 * 60;
const EPG_TIMELINE_TICK_SECONDS = 2 * 60 * 60;
const EPG_TIMELINE_CONTEXT_BEFORE_SECONDS = 60 * 60;
const EPG_TIMELINE_MIN_CONTEXT_BEFORE_SECONDS = 30 * 60;
const EPG_TIMELINE_WINDOW_ANCHOR_SECONDS = 30 * 60;
const EPG_TIMELINE_MAX_PAGE_OFFSET = 1;
const EPG_VISIBLE_CHANNEL_LIMIT = 15;

const moduleLabels = {
  overview: frontendTranslate('module.overview', 'Übersicht'),
  channels: frontendTranslate('module.channels', 'Kanäle'),
  channels2: 'Channels 2',
  channelsort: frontendTranslate('module.channelSort', 'Kanäle sortieren'),
  epg: frontendTranslate('module.epg', 'EPG Zeitleiste'),
  timers: frontendTranslate('module.timers', 'Timer'),
  recordings: frontendTranslate('module.recordings', 'Aufnahmen'),
  searchtimers: frontendTranslate('module.searchTimers', 'Suchtimer'),
  'media-import': 'Media Tools',
  'image-gallery': frontendTranslate('module.imageGallery', 'Bilder'),
  iptv: 'IPTV',
  'online-videothek': frontendTranslate('module.onlineVideothek', 'Online-Videothek'),
  music: frontendTranslate('module.music', 'Musik')
};

function addText(element, text) {
  element.textContent = text;
  return element;
}

function createBadge(label, enabled) {
  const badge = document.createElement('span');
  badge.className = 'badge ' + (enabled ? 'enabled' : 'disabled');
  badge.textContent = label + ': ' + (enabled ? 'ja' : 'nein');
  return badge;
}

function valueOrZero(value) {
  return Number.isFinite(Number(value)) ? Number(value) : 0;
}

function createMetric(label, value) {
  const card = document.createElement('article');
  card.className = 'metric-card';
  const valueElement = addText(document.createElement('div'), String(value));
  valueElement.className = 'metric-value';
  const labelElement = addText(document.createElement('div'), label);
  labelElement.className = 'metric-label';
  card.appendChild(valueElement);
  card.appendChild(labelElement);
  return card;
}

function firstValue(object, keys, fallback) {
  for (const key of keys) {
    if (object && object[key] !== undefined && object[key] !== null && object[key] !== '') {
      return object[key];
    }
  }
  return fallback;
}

function listFromResponse(data, key) {
  if (Array.isArray(data)) {
    return data;
  }
  if (data && Array.isArray(data[key])) {
    return data[key];
  }
  if (data && Array.isArray(data.items)) {
    return data.items;
  }
  return [];
}

function listSearchTimersFromResponse(data) {
  if (Array.isArray(data)) {
    return data;
  }

  if (data && Array.isArray(data.searchTimers)) {
    return data.searchTimers;
  }

  if (data && Array.isArray(data.searchtimers)) {
    return data.searchtimers;
  }

  if (data && Array.isArray(data.timers)) {
    return data.timers;
  }

  if (data && Array.isArray(data.items)) {
    return data.items;
  }

  return [];
}

function searchTimerActive(searchTimer) {
  const value = firstValue(searchTimer, ['active', 'enabled', 'isActive'], false);
  return value === true || value === 'true' || value === 1 || value === '1';
}

function parseFrontendEventEpoch(value) {
  if (value === undefined || value === null || value === '') {
    return 0;
  }

  const number = Number(value);
  if (Number.isFinite(number) && number > 0) {
    return number > 100000000000 ? Math.floor(number / 1000) : Math.floor(number);
  }

  const parsed = Date.parse(String(value));
  if (Number.isFinite(parsed)) {
    return Math.floor(parsed / 1000);
  }

  return 0;
}

function frontendChannelId(channel) {
  return String(firstValue(channel, ['id', 'channelId', 'nativeId'], '')).trim();
}

function frontendEventChannelId(event) {
  return String(firstValue(event, ['channelId', 'channel', 'channel_id'], '')).trim();
}

function frontendEventEnd(event, start) {
  const explicitEnd = parseFrontendEventEpoch(firstValue(event, ['endTime', 'end', 'stopTime'], ''));
  if (explicitEnd > start) {
    return explicitEnd;
  }

  const duration = Number(firstValue(event, ['durationSeconds', 'duration'], 0));
  if (Number.isFinite(duration) && duration > 0 && start > 0) {
    return start + duration;
  }

  return 0;
}

function findCurrentEventForChannel(channel, events, nowSeconds) {
  const channelId = frontendChannelId(channel);
  if (channelId === '') {
    return null;
  }

  for (const event of events) {
    if (frontendEventChannelId(event) !== channelId) {
      continue;
    }

    const start = parseFrontendEventEpoch(firstValue(event, ['startTime', 'start', 'beginTime'], ''));
    const end = frontendEventEnd(event, start);

    if (start > 0 && end > 0 && start <= nowSeconds && nowSeconds < end) {
      return event;
    }
  }

  return null;
}

function attachCurrentEventsToChannelData(channelData, eventData) {
  const channels = listFromResponse(channelData, 'channels');
  const events = listFromResponse(eventData, 'events');
  const nowSeconds = Math.floor(Date.now() / 1000);

  const enrichedChannels = channels.map(channel => Object.assign(
    {},
    channel,
    {
      currentEvent: findCurrentEventForChannel(channel, events, nowSeconds)
    }
  ));

  const result = Array.isArray(channelData)
    ? { channels: enrichedChannels }
    : Object.assign({}, channelData);

  result.channels = enrichedChannels;
  result.events = events;

  return result;
}

function timerIdPart(timer, index) {
  const timerId = firstValue(timer, ['id', 'timerId', 'nativeId'], '');
  const parts = String(timerId).split(':');
  return parts.length > index ? parts[index] : '';
}

function formatVdrClock(value) {
  if (value === undefined || value === null || value === '') {
    return '-';
  }

  const text = String(value).trim();

  if (text === '') {
    return '-';
  }

  if (text.includes(':') || text.includes('-') || text.includes('T')) {
    return text;
  }

  if (/^\d{1,4}$/.test(text)) {
    const padded = text.padStart(4, '0');
    return padded.slice(0, 2) + ':' + padded.slice(2, 4);
  }

  return text;
}

function timerStartValue(timer) {
  const explicit = firstValue(timer, ['startTime', 'beginTime'], '');
  if (explicit !== '') {
    return explicit;
  }

  const raw = firstValue(timer, ['start', 'begin'], '');
  if (raw !== '') {
    return raw;
  }

  return timerIdPart(timer, 3);
}

function timerEndValue(timer) {
  const explicit = firstValue(timer, ['endTime', 'stopTime'], '');
  if (explicit !== '') {
    return explicit;
  }

  const raw = firstValue(timer, ['stop', 'end'], '');
  if (raw !== '') {
    return raw;
  }

  return timerIdPart(timer, 4);
}

function formatTimerStatus(timer) {
  if (timer.recording === true) {
    return 'nimmt auf';
  }

  if (timer.pending === true) {
    return 'wartend';
  }

  if (timer.enabled === true || timer.active === true) {
    return 'aktiv';
  }

  if (timer.enabled === false || timer.active === false) {
    return 'inaktiv';
  }

  const status = firstValue(timer, ['state', 'status'], '-');

  if (status === true || status === 'true') {
    return 'aktiv';
  }

  if (status === false || status === 'false') {
    return 'inaktiv';
  }

  return String(status);
}

function formatDurationSeconds(value) {
  const seconds = Number(value);

  if (!Number.isFinite(seconds) || seconds <= 0) {
    return '-';
  }

  const minutes = Math.round(seconds / 60);

  if (minutes < 60) {
    return String(minutes) + ' min';
  }

  const hours = Math.floor(minutes / 60);
  const remainingMinutes = minutes % 60;

  if (remainingMinutes === 0) {
    return String(hours) + ' h';
  }

  return String(hours) + ' h ' + String(remainingMinutes) + ' min';
}

function formatSizeMb(value) {
  const sizeMb = Number(value);

  if (!Number.isFinite(sizeMb) || sizeMb <= 0) {
    return '-';
  }

  if (sizeMb >= 1024) {
    return (sizeMb / 1024).toFixed(1) + ' GB';
  }

  return String(Math.round(sizeMb)) + ' MB';
}

function formatRecordingStart(value) {
  if (value === undefined || value === null || value === '' || String(value) === '-1') {
    return '-';
  }

  const number = Number(value);

  if (Number.isFinite(number) && number > 1000000000) {
    return new Date(number * 1000).toLocaleString('de-DE', {
      year: 'numeric',
      month: '2-digit',
      day: '2-digit',
      hour: '2-digit',
      minute: '2-digit'
    });
  }

  return String(value);
}

function renderSnapshotMetrics(data) {
  if (typeof window !== 'undefined' && renderSnapshotMetrics.clockTimer != null) {
    window.clearTimeout(renderSnapshotMetrics.clockTimer);
    renderSnapshotMetrics.clockTimer = null;
  }
  detailDataElement.replaceChildren();
  const count = key => data ? valueOrZero(data[key]) : '…';
  const mb = data && data.diskFreeMb;
  const free = Number.isSafeInteger(mb) && mb >= 0
    ? new Intl.NumberFormat('de-DE', {maximumFractionDigits: mb >= 1048576 ? 2 : 1})
        .format(mb / (mb >= 1048576 ? 1048576 : 1024)) + (mb >= 1048576 ? ' TiB' : ' GiB')
    : (data ? '–' : '…');
  detailDataElement.appendChild(createMetric('Freier Aufnahmespeicher', free));
  const recordingMetric = createMetric('Aufnahmen',
    !data || data.recordingCountPending ? '…' :
      data.recordingCountUnavailable ? '–' : count('recordingCount'));
  recordingMetric.id = 'home-recording-count';
  detailDataElement.appendChild(recordingMetric);
  detailDataElement.appendChild(createMetric('Kanäle', count('channelCount')));
  detailDataElement.appendChild(createMetric('Timer', count('timerCount')));
  const timeText = date => date.toLocaleTimeString('de-DE', {hour:'2-digit', minute:'2-digit'});
  const dateText = date => date.toLocaleDateString('de-DE', {day:'2-digit', month:'2-digit', year:'numeric'});
  const now = new Date();
  const clock = createMetric(dateText(now), timeText(now));
  clock.id = 'home-local-clock';
  clock.title = 'Datum und lokale Uhrzeit';
  detailDataElement.appendChild(clock);
  // Only the local clock is updated, never a backend/network poll.
  if (typeof window !== 'undefined' && typeof window.setTimeout === 'function' &&
      clock.firstElementChild && clock.lastElementChild) {
    const tick = () => {
      renderSnapshotMetrics.clockTimer = null;
      if (!clock.isConnected || selectedModule !== 'overview' || !browserSessionFrontendActive) return;
      const date = new Date();
      clock.firstElementChild.textContent = timeText(date);
      clock.lastElementChild.textContent = dateText(date);
      renderSnapshotMetrics.clockTimer = window.setTimeout(tick,
        60000 - date.getSeconds() * 1000 - date.getMilliseconds());
    };
    renderSnapshotMetrics.clockTimer = window.setTimeout(tick,
      60000 - now.getSeconds() * 1000 - now.getMilliseconds());
  }
}


let renderChannelList = function() {
  renderModuleError(
    'Kanalbrowser-Modul nicht geladen',
    new Error('/frontend/channel-browser.js konnte renderChannelList nicht registrieren.')
  );
};


function timerConflictEntries(conflict) {
  if (!conflict || !Array.isArray(conflict.entries)) {
    return [];
  }

  return conflict.entries;
}

function timerConflictCount(report) {
  if (!report || typeof report !== 'object') {
    return 0;
  }

  const count = Number(firstValue(report, ['count', 'total'], 0));
  if (Number.isFinite(count) && count > 0) {
    return count;
  }

  if (Array.isArray(report.conflicts)) {
    return report.conflicts.length;
  }

  return 0;
}

function describeTimerConflictEntry(entry) {
  const timerIndex = firstValue(entry, ['timerIndex', 'timer', 'index'], '-');
  const percentage = firstValue(entry, ['percentage', 'percent'], '-');
  const concurrent = Array.isArray(entry.concurrentTimerIndices)
    ? entry.concurrentTimerIndices.join(', ')
    : String(firstValue(entry, ['concurrentTimerIndices', 'concurrent'], '-'));

  return 'Timer ' + String(timerIndex)
    + ' · ' + String(percentage) + '%'
    + ' · beteiligt: ' + concurrent;
}

function appendTimerConflictSummary(parent, report) {
  const count = timerConflictCount(report);

  if (count <= 0) {
    return;
  }

  const conflicts = Array.isArray(report.conflicts) ? report.conflicts : [];

  const box = document.createElement('article');
  box.className = 'module-placeholder timer-conflict-panel timer-conflict-panel-alert timer-conflict-summary';
  box.setAttribute('role', 'alert');

  const headline = addText(
    document.createElement('h3'),
    String(count) + ' Timerkonflikt' + (count === 1 ? '' : 'e') + ' erkannt'
  );
  box.appendChild(headline);

  const metaParts = [];
  metaParts.push('Quelle: ' + String(firstValue(report, ['source'], 'restfulapi-epgsearch')));

  if (report.checkAdvised === true) {
    metaParts.push('Neuberechnung empfohlen');
  }

  box.appendChild(addText(document.createElement('p'), metaParts.join(' · '))).className = 'timer-conflict-meta';

  const list = document.createElement('div');
  list.className = 'timer-conflict-list';

  conflicts.slice(0, 5).forEach((conflict, index) => {
    const item = document.createElement('div');
    item.className = 'timer-conflict-item';

    item.appendChild(addText(
      document.createElement('div'),
      'Konflikt ' + String(index + 1) + ' · ' + formatTimerConflictTime(conflict.conflictTime)
    )).className = 'timer-conflict-title';

    timerConflictEntries(conflict).forEach(entry => {
      item.appendChild(addText(
        document.createElement('div'),
        describeTimerConflictEntry(entry)
      )).className = 'timer-conflict-entry';
    });

    const raw = firstValue(conflict, ['raw'], '');
    if (raw !== '') {
      item.appendChild(addText(
        document.createElement('div'),
        'RAW: ' + String(raw)
      )).className = 'timer-conflict-raw';
    }

    list.appendChild(item);
  });

  if (conflicts.length > 5) {
    list.appendChild(addText(
      document.createElement('div'),
      'Zeige 5 von ' + String(conflicts.length) + ' Konflikten.'
    )).className = 'timer-conflict-meta';
  }

  box.appendChild(list);
  parent.appendChild(box);
}

function configureTimerBrowserContextBoundary() {
  const timerBrowser = frontendPlatformModule('timers', window.VdrSuiteTimerBrowser);

  if (!timerBrowser ||
      typeof timerBrowser.configureContext !== 'function') {
    return;
  }

  timerBrowser.configureContext({
    detailDataElement: frontendPlatformMountTarget('timers', detailDataElement),
    helpers: window.VdrSuiteFrontendHelpers || null,
    formatTimerStatus: formatTimerStatus,
    formatVdrClock: formatVdrClock,
    timerStartValue: timerStartValue,
    timerEndValue: timerEndValue
  });
}

function renderTimersThroughModule(data, conflictReport) {
  configureTimerBrowserContextBoundary();

  const timerBrowser = frontendPlatformModule('timers', window.VdrSuiteTimerBrowser);

  if (!timerBrowser || typeof timerBrowser.renderList !== 'function') {
    throw new Error('Timer browser module render API is not available');
  }

  return timerBrowser.renderList(data, conflictReport);
}

function formatTimerConflictTime(value) {
  const number = Number(value);

  if (Number.isFinite(number) && number > 1000000000) {
    return new Date(number * 1000).toLocaleString("de-DE", {
      year: "numeric",
      month: "2-digit",
      day: "2-digit",
      hour: "2-digit",
      minute: "2-digit"
    });
  }

  return formatVdrClock(value);
}

function renderTimerConflictsThroughModule(report, timers, error) {
  configureTimerBrowserContextBoundary();

  const timerBrowser = frontendPlatformModule('timers', window.VdrSuiteTimerBrowser);

  if (!timerBrowser || typeof timerBrowser.renderConflicts !== 'function') {
    throw new Error('Timer browser module conflict render API is not available');
  }

  return timerBrowser.renderConflicts(report, timers, error);
}

function appendTimerConflictPanel(report, timers, error) {
  return renderTimerConflictsThroughModule(report, timers, error);
}

function loadTimerConflictPanel(timers) {
  const clientApi = frontendPlatformClientApi();
  const backend = selectedEpgBackendId();
  const sequence = timerLoadSequence;
  const current = () => browserSessionFrontendActive &&
    selectedModule === 'timers' && selectedEpgBackendId() === backend &&
    timerLoadSequence === sequence;

  if (!clientApi || typeof clientApi.fetchClientTimerConflicts !== "function") {
    if (current()) appendTimerConflictPanel(null, timers,
      new Error("Client API wrapper is not available"));
    return Promise.resolve();
  }

  return clientApi.fetchClientTimerConflicts({backendId: backend})
    .then(report => {
      if (current()) appendTimerConflictPanel(report, timers, null);
    })
    .catch(error => {
      if (current()) appendTimerConflictPanel(null, timers, error);
    });
}

let timerBrowserContext = Object.freeze({});

function configureAppOwnedTimerBrowserContext(context) {
  timerBrowserContext = Object.freeze(Object.assign({}, context || {}));
}

function unavailableAppOwnedTimerRenderList() {
  throw new Error('Timer list rendering is owned by web/frontend/modules/timers.js');
}

const timerBrowserApi = Object.freeze({
  configureContext: configureAppOwnedTimerBrowserContext,
  renderList: unavailableAppOwnedTimerRenderList,
  load: loadTimers,
  loadConflicts: loadTimerConflictPanel
});

window.VdrSuiteTimerBrowser = window.VdrSuiteTimerBrowser || timerBrowserApi;

function registerAppOwnedTimerModule() {
  if (!window.VdrSuitePlatform ||
      typeof window.VdrSuitePlatform.registerModule !== 'function' ||
      typeof window.VdrSuitePlatform.hasModule !== 'function' ||
      window.VdrSuitePlatform.hasModule('timers')) {
    return;
  }

  window.VdrSuitePlatform.registerModule('timers', timerBrowserApi);
}

registerAppOwnedTimerModule();

function formatEpgClockFromEpoch(epochSeconds) {
  const value = Number(epochSeconds);
  if (!Number.isFinite(value) || value <= 0) {
    return '--:--';
  }

  return new Date(value * 1000).toLocaleTimeString('de-DE', {
    hour: '2-digit',
    minute: '2-digit'
  });
}

function epgEventTitle(event) {
  return String(firstValue(event, ['title', 'name', 'eventTitle', 'shortText'], 'Ohne Titel'));
}

function epgEventSubtitle(event) {
  return String(firstValue(event, ['subtitle', 'shortText', 'description'], ''));
}

function epgChannelTitle(channel, index) {
  return String(firstValue(
    channel,
    ['name', 'channelName', 'title', 'displayName', 'id', 'channelId'],
    'Kanal ' + String(index + 1)
  ));
}

function epgEventDescription(event) {
  return String(firstValue(event, ['description', 'longText', 'details', 'synopsis'], ''));
}

function buildEpgVisibleEventIndex(visibleChannels, events, bounds) {
  const index = new Map();
  const visibleChannelIds = new Set();

  visibleChannels.forEach(channel => {
    const channelId = frontendChannelId(channel);
    index.set(channelId, []);

    if (channelId !== '') {
      visibleChannelIds.add(channelId);
    }
  });

  events.forEach(event => {
    const channelId = frontendEventChannelId(event);

    if (!visibleChannelIds.has(channelId)) {
      return;
    }

    const start = parseFrontendEventEpoch(firstValue(event, ['startTime', 'start', 'beginTime'], ''));
    const end = frontendEventEnd(event, start);

    if (start <= 0 || end <= 0 || end <= bounds.start || start >= bounds.end) {
      return;
    }

    index.get(channelId).push({ event, start, end });
  });

  index.forEach(entries => {
    entries.sort((left, right) => left.start - right.start);
  });

  return index;
}

function epgIndexedEventsForChannel(eventIndex, channel) {
  return eventIndex.get(frontendChannelId(channel)) || [];
}

function formatEpgDuration(start, end) {
  if (!Number.isFinite(start) || !Number.isFinite(end) || end <= start) {
    return '-';
  }

  const minutes = Math.round((end - start) / 60);
  if (minutes < 60) {
    return String(minutes) + ' min';
  }

  const hours = Math.floor(minutes / 60);
  const rest = minutes % 60;

  if (rest === 0) {
    return String(hours) + ' h';
  }

  return String(hours) + ' h ' + String(rest) + ' min';
}

function appendEpgDetailMeta(parent, label, value) {
  const item = document.createElement('div');
  item.className = 'epg-detail-meta-item';

  const key = addText(document.createElement('span'), label);
  key.className = 'epg-detail-meta-label';

  const val = addText(document.createElement('strong'), String(value));
  val.className = 'epg-detail-meta-value';

  item.appendChild(key);
  item.appendChild(val);
  parent.appendChild(item);
}

function epgDetailChannelName(event, channel, catalog) {
  const channelId = frontendEventChannelId(event) || frontendChannelId(channel);
  const nameOf = candidate => String(firstValue(candidate,
    ['name', 'channelName', 'title', 'displayName'], '')).trim();
  const channelName = frontendChannelId(channel) === channelId ? nameOf(channel) : '';
  const eventName = String(firstValue(event, ['channelName', 'channelTitle'], '')).trim();
  const match = listFromResponse(catalog, 'channels').find(entry => frontendChannelId(entry) === channelId);
  return [channelName, eventName, nameOf(match)].find(name => name && name !== channelId) || '';
}

function appendEpgDetailChannelMeta(parent, event, channel) {
  const channelId = frontendEventChannelId(event) || frontendChannelId(channel);
  const backendId = String(firstValue(event, ['backendId', 'backend'], selectedEpgBackendId()));
  const catalog = epgLoadedBackendId === backendId ? currentChannels : null;
  const item = document.createElement('div');
  item.className = 'epg-detail-meta-item';
  const key = addText(document.createElement('span'), 'Sender');
  key.className = 'epg-detail-meta-label';
  const value = document.createElement('strong');
  value.className = 'epg-detail-meta-value epg-detail-channel-brand';
  item.appendChild(key);
  item.appendChild(value);
  parent.appendChild(item);

  function paint(name) {
    const label = name || 'Sendername nicht verfügbar';
    value.replaceChildren();
    if (name && typeof createChannelLogoElement === 'function') {
      const logo = createChannelLogoElement(name, channelId);
      logo.classList.add('epg-channel-logo');
      value.appendChild(logo);
    }
    value.appendChild(addText(document.createElement('span'), label));
  }

  const name = epgDetailChannelName(event, channel, catalog);
  paint(name);
  if (name || !channelId) return;
  // Details opened from a search/genre can contain only a channel ID.
  // Resolve it from the existing backend-scoped channel catalogue once.
  const api = frontendPlatformClientApi();
  if (api && typeof api.fetchClientChannels === 'function') {
    api.fetchClientChannels({query: {backend: backendId}, compactCatalog: true, cache: 'no-store'})
      .then(data => paint(epgDetailChannelName(event, channel, data)))
      .catch(() => {});
  }
}

function formatEpgTimerDay(epochSeconds) {
  const date = new Date(epochSeconds * 1000);
  const year = String(date.getFullYear());
  const month = String(date.getMonth() + 1).padStart(2, '0');
  const day = String(date.getDate()).padStart(2, '0');

  return year + '-' + month + '-' + day;
}

function formatEpgTimerClockValue(epochSeconds) {
  const date = new Date(epochSeconds * 1000);
  return Number(
    String(date.getHours()).padStart(2, '0') +
    String(date.getMinutes()).padStart(2, '0')
  );
}

let epgTimerDetailSyncInFlight = null;
let epgTimerDetailSyncPending = false;
let epgTimerDetailSyncScheduled = false;
let epgLiveTimerCache = [];

function epgTimerDetailCards() {
  return Array.from(document.querySelectorAll('[data-epg-timer-sync="true"]'));
}

function epgTimerText(value) {
  return String(value || '')
    .trim()
    .replace(/\s+/g, ' ')
    .toLowerCase();
}

function epgTimerEpochSeconds(value) {
  const parsed = parseFrontendEventEpoch(value);
  if (Number.isFinite(parsed) && parsed > 0) {
    return parsed;
  }

  const numeric = Number(value);
  if (Number.isFinite(numeric) && numeric > 1000000000) {
    return numeric;
  }

  const date = new Date(String(value || ''));
  if (!Number.isNaN(date.getTime())) {
    return Math.floor(date.getTime() / 1000);
  }

  return 0;
}

function epgTimerDetailMetadata(detail) {
  return {
    channelId: String(detail.dataset.epgTimerChannelId || ''),
    eventId: String(detail.dataset.epgTimerEventId || ''),
    title: String(detail.dataset.epgTimerTitle || ''),
    start: Number(detail.dataset.epgTimerStart || 0),
    end: Number(detail.dataset.epgTimerEnd || 0),
    createdTimerId: String(detail.dataset.epgTimerCreatedTimerId || '')
  };
}

function epgTimerFromResponse(data) {
  return listFromResponse(data, 'timers');
}

function epgTimerMatchesDetail(timer, metadata) {
  const timerId = String(firstValue(timer, ['timerId', 'id', 'nativeId'], ''));
  if (metadata.createdTimerId !== '' && timerId !== '') {
    return metadata.createdTimerId === timerId;
  }

  const timerChannelId = String(firstValue(timer, ['channelId', 'channel'], ''));
  if (metadata.channelId !== '' && timerChannelId !== '' && metadata.channelId !== timerChannelId) {
    return false;
  }

  const timerEventId = String(firstValue(timer, ['eventId', 'eventID', 'eventNativeId'], ''));
  if (metadata.eventId !== '' && timerEventId !== '') {
    return metadata.eventId === timerEventId;
  }

  const timerTitle = epgTimerText(firstValue(timer, ['title', 'name', 'eventTitle'], ''));
  const detailTitle = epgTimerText(metadata.title);
  const titleMatches = timerTitle !== '' && detailTitle !== '' && timerTitle === detailTitle;

  const timerStart = epgTimerEpochSeconds(firstValue(timer, ['startTime', 'start', 'beginTime'], ''));
  const timerEnd = epgTimerEpochSeconds(firstValue(timer, ['endTime', 'stop', 'stopTime'], ''));

  const startMatches =
    metadata.start > 0 &&
    timerStart > 0 &&
    Math.abs(timerStart - metadata.start) <= 180;

  const endMatches =
    metadata.end > 0 &&
    timerEnd > 0 &&
    Math.abs(timerEnd - metadata.end) <= 180;

  // Native CREATE may start much earlier and stop much later than EPG
  // because VDR owns up to 24h of recording margins per boundary.
  const paddedWindowMatches = timerStart > 0 && timerEnd > 0 &&
    timerStart <= metadata.start && metadata.start - timerStart <= 86400 &&
    timerEnd >= metadata.end && timerEnd - metadata.end <= 86400;
  return startMatches && (endMatches || titleMatches) ||
    (titleMatches && paddedWindowMatches);
}

function clearEpgTimerSuccessFeedback(container) {
  container.querySelectorAll('[data-epg-timer-status="true"].success').forEach(element => {
    element.remove();
  });
}

function setEpgTimerDetailState(detail, matchingTimer) {
  const button = detail.querySelector('[data-epg-create-timer-action="true"]');
  if (!button) return;

  // Authoritative native readback may arrive before the POST response.
  // Never ignore an already created timer because its button is pending.
  if (matchingTimer) {
    const timerId = String(firstValue(matchingTimer, ['timerId', 'id', 'nativeId'], ''));
    if (timerId !== '') {
      detail.dataset.epgTimerCreatedTimerId = timerId;
    }

    detail.dataset.epgTimerState = 'present';
    detail.dataset.epgTimerSubmissionPending = 'false';
    detail.querySelectorAll('[data-epg-timer-status="true"].error').forEach(element => {
      element.remove();
    });
    button.disabled = true;
    button.classList.remove('pending');
    button.classList.add('timer-present');
    const recording = firstValue(matchingTimer, ['recording'], null);
    const isRecording = recording === null
      ? (Number(firstValue(matchingTimer, ['flags'], 0)) & 8) !== 0
      : recording === true || recording === 1 || recording === '1' || recording === 'true';
    button.textContent = isRecording ? 'Nimmt auf' : 'Timer vorhanden';
    button.title = 'Für diese EPG-Sendung existiert bereits ein Timer.';
    return;
  }

  if (button.classList.contains('pending')) return;

  if (detail.dataset.epgTimerState === 'present') {
    clearEpgTimerSuccessFeedback(detail);
  }

  if (detail.dataset.epgTimerSubmissionPending === 'true') {
    button.disabled = true;
    button.textContent = 'Auftrag prüfen';
    button.title = 'Auftragsergebnis im Timerbereich prüfen, keinen zweiten Timer anlegen.';
    return;
  }

  detail.dataset.epgTimerState = 'absent';
  detail.dataset.epgTimerCreatedTimerId = '';
  button.disabled = false;
  button.classList.remove('timer-present');
  button.textContent = 'Timer erstellen';
  button.title = 'Timer aus dieser EPG-Sendung auf dem ausgewählten VDR erstellen.';
}

function syncEpgTimerDetailWithTimers(detail, timers) {
  const metadata = epgTimerDetailMetadata(detail);
  const matchingTimer = timers.find(timer => epgTimerMatchesDetail(timer, metadata));
  setEpgTimerDetailState(detail, matchingTimer || null);
}

function syncEpgTimerDetailStates() {
  if (!browserSessionFrontendActive || document.hidden) return;
  const backendId = selectedEpgBackendId();
  const scopedDetails = () => epgTimerDetailCards().filter(detail =>
    detail.dataset.epgTimerBackendId === backendId);
  if (!scopedDetails().length) {
    epgTimerDetailSyncPending = false;
    return;
  }
  if (epgTimerDetailSyncInFlight) {
    epgTimerDetailSyncPending = true;
    return;
  }

  const request = {};
  epgTimerDetailSyncInFlight = request;
  epgTimerDetailSyncPending = false;
  const current = () => epgTimerDetailSyncInFlight === request &&
    browserSessionFrontendActive && selectedEpgBackendId() === backendId;
  window.VdrSuiteClientApi.fetchClientTimers({ backendId, cache: 'no-store' })
    .then(data => {
      if (!current()) return;
      epgLiveTimerCache = epgTimerFromResponse(data);
      scopedDetails().forEach(detail => {
        syncEpgTimerDetailWithTimers(detail, epgLiveTimerCache);
      });
    })
    .catch(() => {
      /* Keep the existing state on failure; the next hint or opening reads again. */
    })
    .finally(() => {
      if (epgTimerDetailSyncInFlight !== request) return;
      epgTimerDetailSyncInFlight = null;
      if (epgTimerDetailSyncPending) startEpgTimerDetailSync();
    });
}

function startEpgTimerDetailSync() {
  if (epgTimerDetailSyncScheduled) return;
  epgTimerDetailSyncScheduled = true;
  // Card creation and mount occur in the same turn; no fixed 250-ms delay.
  Promise.resolve().then(() => {
    epgTimerDetailSyncScheduled = false;
    syncEpgTimerDetailStates();
  });
}

function syncEpgTimerDetailStatesSoon() {
  startEpgTimerDetailSync();
}

function buildEpgTimerCreatePayload(event, channel) {
  // Public v1 accepts only the exact EPG identity. VDR owns recording
  // margins, dates, priorities, native timer projection and conflict checks.
  return {
    backendId: selectedEpgBackendId(),
    channelId: frontendEventChannelId(event) || frontendChannelId(channel),
    eventId: String(firstValue(event, ['eventId', 'id', 'nativeId'], ''))
  };
}

function clearEpgTimerFeedback(container) {
  container.querySelectorAll('[data-epg-timer-preview="true"], [data-epg-timer-status="true"]').forEach(element => {
    element.remove();
  });
}

function appendEpgTimerFeedback(container, element) {
  // The technical line lives inside a disclosure <details>. insertBefore
  // requires a direct child; using the nested line throws NotFoundError.
  let anchor = container.querySelector('.epg-event-technical');
  while (anchor && anchor.parentNode !== container) anchor = anchor.parentNode;
  if (anchor) {
    container.insertBefore(element, anchor);
    return;
  }

  container.appendChild(element);
}

function showEpgTimerPayloadPreview(container, event, channel) {
  clearEpgTimerFeedback(container);

  const payload = buildEpgTimerCreatePayload(event, channel);

  const preview = document.createElement('div');
  preview.className = 'epg-timer-preview';
  preview.dataset.epgTimerPreview = 'true';

  preview.appendChild(addText(document.createElement('h4'), 'Timer-Vorschau'));

  const summary = document.createElement('div');
  summary.className = 'epg-timer-preview-summary';

  appendEpgDetailMeta(summary, 'Backend', payload.backendId);
  appendEpgDetailChannelMeta(summary, event, channel);
  appendEpgDetailMeta(summary, 'Titel', epgEventTitle(event));
  appendEpgDetailMeta(summary, 'Ereignis-ID', payload.eventId || '-');
  const eventStart = parseFrontendEventEpoch(firstValue(event, ['startTime', 'start', 'beginTime'], ''));
  const eventEnd = frontendEventEnd(event, eventStart);
  appendEpgDetailMeta(summary, 'EPG-Beginn', formatEpgClockFromEpoch(eventStart));
  appendEpgDetailMeta(summary, 'EPG-Ende', formatEpgClockFromEpoch(eventEnd));

  preview.appendChild(summary);

  const note = addText(
    document.createElement('p'),
    'Noch nicht gesendet. API v1 verwendet die EPG-Identität und den aktuellen ETag. ' +
    'VDR-Suite übernimmt Vor-/Nachlauf, genaue Aufnahmezeiten und Konfliktprüfung aus dem VDR.'
  );
  note.className = 'epg-timer-preview-note';
  preview.appendChild(note);

  const code = addText(document.createElement('pre'), JSON.stringify(payload, null, 2));
  code.className = 'epg-timer-preview-code';
  preview.appendChild(code);

  appendEpgTimerFeedback(container, preview);
}

function epgTimerResultDetails(result) {
  const details = [];

  if (result && Array.isArray(result.errors)) {
    result.errors.forEach(error => details.push(String(error)));
  }

  if (result && Array.isArray(result.warnings)) {
    result.warnings.forEach(warning => details.push(String(warning)));
  }

  return details;
}

function showEpgTimerStatus(container, success, title, message, details) {
  clearEpgTimerFeedback(container);

  const status = document.createElement('div');
  status.className = 'epg-timer-status ' + (success ? 'success' : 'error');
  status.dataset.epgTimerStatus = 'true';

  status.appendChild(addText(document.createElement('h4'), title));
  status.appendChild(addText(document.createElement('p'), message));

  if (Array.isArray(details) && details.length > 0) {
    const list = document.createElement('ul');
    details.forEach(detail => {
      list.appendChild(addText(document.createElement('li'), String(detail)));
    });
    status.appendChild(list);
  }

  appendEpgTimerFeedback(container, status);
}

function parseEpgTimerCreateResponse(response, text) {
  let data = {};

  if (text !== '') {
    try {
      data = JSON.parse(text);
    } catch (parseError) {
      data = { message: text };
    }
  }

  if (!response.ok) {
    const message = String(data.error || data.message || ('HTTP ' + String(response.status)));
    const error = new Error(message);
    error.data = data;
    throw error;
  }

  return data;
}

function validateEpgTimerPayload(payload) {
  const missing = [];

  if (!payload.backendId) {
    missing.push('Backend fehlt');
  }

  if (!payload.channelId) {
    missing.push('Kanal-ID fehlt');
  }

  if (!payload.eventId) {
    missing.push('Native EPG-Ereignis-ID fehlt');
  }

  return missing;
}

function createEpgTimerFromDetail(container, event, channel, button) {
  if (container.dataset.epgTimerSubmissionPending === 'true') return Promise.resolve(null);
  const payload = buildEpgTimerCreatePayload(event, channel);
  const validationErrors = validateEpgTimerPayload(payload);

  if (validationErrors.length > 0) {
    showEpgTimerStatus(
      container,
      false,
      'Timer kann nicht erstellt werden',
      'Die EPG-Sendung enthält nicht alle nötigen Timerdaten.',
      validationErrors
    );
    return;
  }

  const originalLabel = button ? button.textContent : '';
  if (button) {
    button.disabled = true;
    button.classList.add('pending');
    button.textContent = 'Erstelle …';
  }

  clearEpgTimerFeedback(container);
  const api = window.VdrSuiteClientApi;
  if (!api || typeof api.fetchClientEpgTimerIntentCreate !== 'function') {
    showEpgTimerStatus(container, false, 'Timer nicht verfügbar', 'API v1 ist nicht verfügbar.');
    if (button) {
      button.disabled = false;
      button.classList.remove('pending');
      button.textContent = originalLabel;
    }
    return Promise.resolve(null);
  }
  // An uncertain POST must never become another CREATE with a fresh key
  // just because the browser did not receive the backend outcome.
  container.dataset.epgTimerSubmissionPending = 'true';
  if(container.iptvProgrammeCurrent){
    payload.expectedProgramme={startTime:event.startTime,endTime:event.endTime,title:event.title,
      current:container.iptvProgrammeCurrent};
  }
  return api.fetchClientEpgTimerIntentCreate(payload)
    .then(result => {
      if (container.dataset.epgTimerState === 'present') return result;
      const operation = result && (result.operation || result);
      if (!operation || !operation.operationId) {
        throw new Error('Auftragsergebnis unklar. Bitte den Backend-Zustand prüfen.');
      }
      container.dataset.epgTimerOperationId = String(operation.operationId);
      const succeeded = operation.state === 'succeeded';
      showEpgTimerStatus(
        container, true,
        succeeded ? 'Timer erstellt' : 'Timerauftrag angenommen',
        succeeded ? 'Auftrag vom Backend bestätigt.' :
          'Auftrag ' + operation.operationId +
          ' wurde angenommen. Die Erstellung bitte im Timerbereich prüfen.'
      );
      if (button) {
        button.classList.remove('pending');
        button.textContent = succeeded ? 'Timer erstellt' : 'Auftrag prüfen';
      }
      syncEpgTimerDetailStatesSoon();
      return result;
    })
    .catch(error => {
      if (container.dataset.epgTimerState === 'present') return null;
      showEpgTimerStatus(
        container, false, 'Timerauftrag nicht bestätigt',
        String((error && error.message) || 'Das Ergebnis ist unklar.') +
          ' Vor einem neuen Auftrag den Backend-Zustand prüfen.'
      );
      if (button) {
        button.classList.remove('pending');
        button.textContent = 'Auftrag prüfen';
      }
      syncEpgTimerDetailStatesSoon();
      return null;
    });
}

function createEpgDetailAction(label, hint, onClick) {
  const button = document.createElement('button');
  button.type = 'button';
  button.className = 'epg-detail-action';
  button.textContent = label;
  button.title = hint;

  if (typeof onClick === 'function') {
    button.disabled = false;
    button.addEventListener('click', onClick);
  } else {
    button.disabled = true;
  }

  return button;
}

function setEpgLiveActionStatus(detail, message, error) {
  if (!detail || typeof detail.querySelector !== 'function') return;
  const status = detail.querySelector('[data-epg-live-status="true"]');
  if (!status) return;
  status.textContent = String(message || '');
  status.hidden = status.textContent === '';
  status.classList.toggle('error', Boolean(error));
}

function openEpgChannelLive(detail, channel, button) {
  const liveOwner = window.VdrSuiteLiveTvView;
  const liveEntry = document.querySelector('[data-brand-module="livetv"]')
    || document.querySelector('[data-brand-module="channels2"]');
  const originalLabel = button ? button.textContent : 'Sender live';

  if (!liveOwner ||
      typeof liveOwner.startChannel !== 'function' ||
      !liveEntry ||
      typeof liveEntry.click !== 'function') {
    setEpgLiveActionStatus(
      detail,
      'Live-TV Navigation ist derzeit nicht verfügbar.',
      true
    );
    return Promise.resolve(null);
  }

  if (button) {
    button.disabled = true;
    button.classList.add('pending');
    button.textContent = 'Live-TV startet …';
  }
  setEpgLiveActionStatus(
    detail,
    'Öffne ' + epgChannelTitle(channel, 0) + ' im Live-TV …',
    false
  );

  liveEntry.click();

  let request = null;
  try {
    request = liveOwner.startChannel(channel);
  } catch (error) {
    request = Promise.reject(error);
  }

  return Promise.resolve(request)
    .then(playback => {
      if (!playback) {
        throw new Error('Live-TV konnte für diesen Sender nicht gestartet werden.');
      }
      setEpgLiveActionStatus(detail, 'Live-TV gestartet.', false);
      return playback;
    })
    .catch(error => {
      setEpgLiveActionStatus(
        detail,
        error && error.message
          ? error.message
          : 'Live-TV konnte nicht gestartet werden.',
        true
      );
      return null;
    })
    .finally(() => {
      if (!button) return;
      button.disabled = false;
      button.classList.remove('pending');
      button.textContent = originalLabel;
    });
}

function createEpgEventDetailCard(event, channel) {
  const start = parseFrontendEventEpoch(firstValue(event, ['startTime', 'start', 'beginTime'], ''));
  const end = frontendEventEnd(event, start);
  const detail = document.createElement('article');
  detail.className = 'module-placeholder epg-event-detail epg-event-detail-action-panel';

  const syncEventId = String(firstValue(event, ['eventId', 'id', 'nativeId'], ''));
  const syncChannelId = frontendEventChannelId(event) || frontendChannelId(channel);

  detail.dataset.epgTimerSync = 'true';
  detail.dataset.epgTimerBackendId = selectedEpgBackendId();
  detail.dataset.epgTimerState = 'unknown';
  detail.dataset.epgTimerEventId = syncEventId;
  detail.dataset.epgTimerChannelId = syncChannelId;
  detail.dataset.epgTimerTitle = epgEventTitle(event);
  detail.dataset.epgTimerStart = String(start);
  detail.dataset.epgTimerEnd = String(end);
  detail.dataset.epgTimerCreatedTimerId = '';

  const hero = document.createElement('div');
  hero.className = 'epg-detail-hero';

  const eyebrow = addText(document.createElement('div'), 'EPG-Details');
  eyebrow.className = 'epg-detail-eyebrow';
  hero.appendChild(eyebrow);

  const title = addText(document.createElement('h3'), epgEventTitle(event));
  title.className = 'epg-detail-title';
  hero.appendChild(title);

  const subtitle = epgEventSubtitle(event);
  if (subtitle !== '') {
    const subtitleElement = addText(document.createElement('p'), subtitle);
    subtitleElement.className = 'epg-detail-subtitle';
    hero.appendChild(subtitleElement);
  }

  detail.appendChild(hero);

  const metaGrid = document.createElement('div');
  metaGrid.className = 'epg-detail-meta-grid';

  appendEpgDetailChannelMeta(metaGrid, event, channel);
  appendEpgDetailMeta(metaGrid, 'Zeit', formatEpgClockFromEpoch(start) + '–' + formatEpgClockFromEpoch(end));
  appendEpgDetailMeta(metaGrid, 'Dauer', formatEpgDuration(start, end));
  appendEpgDetailMeta(metaGrid, 'Backend', selectedEpgBackendId());

  detail.appendChild(metaGrid);

  const description = epgEventDescription(event);
  if (description !== '' && description !== subtitle) {
    const descriptionBox = document.createElement('div');
    descriptionBox.className = 'epg-detail-description';
    descriptionBox.appendChild(addText(document.createElement('h4'), 'Beschreibung'));
    descriptionBox.appendChild(addText(document.createElement('p'), description));
    detail.appendChild(descriptionBox);
  }

  const actions = document.createElement('div');
  actions.className = 'epg-detail-actions';
  actions.setAttribute('aria-label', 'EPG Aktionen');

  const liveAction = createEpgDetailAction(
    'Sender live',
    'Diesen Sender im bestehenden Live-TV-Player öffnen.',
    clickEvent => openEpgChannelLive(detail, channel, clickEvent.currentTarget)
  );
  liveAction.classList.add('primary');
  liveAction.dataset.epgLiveAction = 'true';
  actions.appendChild(liveAction);

  const createTimerAction = createEpgDetailAction(
    'Timer erstellen',
    'Timer aus dieser EPG-Sendung auf dem ausgewählten VDR erstellen.',
    clickEvent => createEpgTimerFromDetail(detail, event, channel, clickEvent.currentTarget)
  );
  createTimerAction.classList.add('primary');
  createTimerAction.dataset.epgCreateTimerAction = 'true';
  actions.appendChild(createTimerAction);

  actions.appendChild(createEpgDetailAction(
    'Timerdaten prüfen',
    'Timerdaten aus dieser EPG-Sendung berechnen und anzeigen.',
    () => showEpgTimerPayloadPreview(detail, event, channel)
  ));
  actions.appendChild(createEpgDetailAction('Suchtimer', 'Aktion vorbereitet. Echte Suchtimer-Anbindung folgt später.'));
  actions.appendChild(createEpgDetailAction('Mehr …', 'Weitere EPG-Aktionen werden später angebunden.'));

  detail.appendChild(actions);

  const liveStatus = document.createElement('p');
  liveStatus.className = 'epg-detail-live-status';
  liveStatus.dataset.epgLiveStatus = 'true';
  liveStatus.setAttribute('role', 'status');
  liveStatus.hidden = true;
  detail.appendChild(liveStatus);

  const eventId = syncEventId;
  const channelId = syncChannelId;
  const technical = [];

  if (channelId !== '') {
    technical.push('channelId=' + channelId);
  }

  if (eventId !== '') {
    technical.push('eventId=' + String(eventId));
  }

  if (technical.length > 0) {
    const technicalDetails = document.createElement('details');
    technicalDetails.appendChild(addText(document.createElement('summary'), 'Technische Details'));
    const technicalLine = addText(document.createElement('p'), technical.join(' · '));
    technicalLine.className = 'epg-event-technical';
    technicalDetails.appendChild(technicalLine);
    detail.appendChild(technicalDetails);
  }

  syncEpgTimerDetailStatesSoon();

  return detail;
}

function renderEpgSideDetail() {
  const holder = detailDataElement.querySelector('[data-epg-side-detail="true"]');

  if (!holder) {
    return;
  }

  holder.replaceChildren();

  if (!selectedEpgDetail || !selectedEpgDetail.event || !selectedEpgDetail.channel) {
    const empty = document.createElement('article');
    empty.className = 'module-placeholder epg-detail-empty';
    empty.appendChild(addText(document.createElement('h3'), 'EPG-Details'));
    empty.appendChild(addText(document.createElement('p'), 'Sendung anklicken, dann erscheinen die Details hier.'));
    holder.appendChild(empty);
    return;
  }

  holder.appendChild(createEpgEventDetailCard(selectedEpgDetail.event, selectedEpgDetail.channel));
}

function alignEpgSideDetailToSource(sourceElement) {
  (void sourceElement);

  const holder = detailDataElement.querySelector('[data-epg-side-detail="true"]');
  if (holder) {
    holder.style.removeProperty('--epg-detail-top');
  }
}

function renderEpgEventDetail(event, channel, sourceElement) {
  selectedEpgDetail = { event, channel };

  if (
    isMobileEpgLayout()
    && sourceElement
    && sourceElement.classList
    && sourceElement.classList.contains('epg-program-event')
  ) {
    renderMobileEpgInlineDetail(event, channel, sourceElement);
    return;
  }

  clearMobileEpgInlineDetails(null);
  renderEpgSideDetail();
  alignEpgSideDetailToSource(sourceElement);

  const holder = detailDataElement.querySelector('[data-epg-side-detail="true"]');
  const desktop = window.matchMedia && window.matchMedia('(min-width: 1100px)').matches;

  if (holder && !desktop) {
    holder.scrollIntoView({ behavior: 'smooth', block: 'start' });
  }
}

function isMobileEpgLayout() {
  return window.matchMedia && window.matchMedia('(max-width: 720px)').matches;
}

function clearMobileEpgInlineDetails(focusElement) {
  detailDataElement.querySelectorAll('[data-epg-inline-detail="true"]').forEach(element => {
    element.remove();
  });

  detailDataElement.querySelectorAll('.epg-program-card-expanded').forEach(card => {
    card.classList.remove('epg-program-card-expanded');
  });

  detailDataElement.querySelectorAll('.epg-program-event.selected').forEach(button => {
    button.classList.remove('selected');
    button.removeAttribute('aria-expanded');
  });

  if (focusElement && typeof focusElement.focus === 'function') {
    try {
      focusElement.focus({ preventScroll: true });
    } catch (focusError) {
      void focusError;
      focusElement.focus();
    }
  }
}

function renderMobileEpgInlineDetail(event, channel, sourceElement) {
  const card = sourceElement ? sourceElement.closest('.epg-program-card') : null;
  const events = card ? card.querySelector('.epg-program-events') : null;

  if (!card || !events) {
    renderEpgSideDetail();
    alignEpgSideDetailToSource(sourceElement);
    return;
  }

  clearMobileEpgInlineDetails(null);

  card.classList.add('epg-program-card-expanded');
  sourceElement.classList.add('selected');
  sourceElement.setAttribute('aria-expanded', 'true');

  const inline = document.createElement('section');
  inline.className = 'epg-program-inline-detail';
  inline.dataset.epgInlineDetail = 'true';

  const back = document.createElement('button');
  back.type = 'button';
  back.className = 'epg-mobile-back-button';
  back.textContent = 'Zurück zur EPG-Liste';
  back.addEventListener('click', () => {
    selectedEpgDetail = null;
    clearMobileEpgInlineDetails(sourceElement);
    renderEpgSideDetail();
    resumeEpgTimelineLive();
  });

  inline.appendChild(back);
  inline.appendChild(createEpgEventDetailCard(event, channel));

  events.insertAdjacentElement('afterend', inline);
  renderEpgSideDetail();

  window.setTimeout(() => {
    inline.scrollIntoView({ behavior: 'smooth', block: 'nearest' });
  }, 30);
}

function createEpgEventCard(entry, channel) {
  const event = entry.event;
  const button = document.createElement('button');
  button.type = 'button';
  button.className = 'epg-event-card';
  button.setAttribute('aria-label', 'EPG Details für ' + epgEventTitle(event) + ' öffnen');

  const time = addText(
    document.createElement('div'),
    (new Date(entry.start * 1000).toLocaleDateString('de-DE', { weekday: 'short', day: '2-digit', month: '2-digit' }) + ' ' + formatEpgClockFromEpoch(entry.start) + '–' + formatEpgClockFromEpoch(entry.end))
  );
  time.className = 'epg-event-time';

  const title = addText(document.createElement('div'), epgEventTitle(event));
  title.className = 'epg-event-title';

  const subtitle = epgEventSubtitle(event);
  button.appendChild(time);
  button.appendChild(title);

  if (subtitle !== '') {
    const subtitleElement = addText(document.createElement('div'), subtitle);
    subtitleElement.className = 'epg-event-subtitle';
    button.appendChild(subtitleElement);
  }

  button.addEventListener('click', clickEvent => {
    if (Date.now() < epgSuppressClickUntil) {
      clickEvent.preventDefault();
      return;
    }

    renderEpgEventDetail(event, channel, clickEvent.currentTarget);
  });
  return button;
}

function epgTimelineBounds(nowSeconds) {
  const baseStart = Math.floor(
    (nowSeconds - EPG_TIMELINE_CONTEXT_BEFORE_SECONDS) / EPG_TIMELINE_WINDOW_ANCHOR_SECONDS
  ) * EPG_TIMELINE_WINDOW_ANCHOR_SECONDS;

  const pageOffset = Math.max(
    0,
    Math.min(EPG_TIMELINE_MAX_PAGE_OFFSET, Number(epgTimeWindowPageOffset || 0))
  );

  const start = baseStart + (pageOffset * EPG_TIMELINE_VISIBLE_SECONDS);

  return {
    start,
    end: start + EPG_TIMELINE_VISIBLE_SECONDS,
    duration: EPG_TIMELINE_VISIBLE_SECONDS
  };
}

function epgTimelineDisplayBounds(nowSeconds, visibleChannels, events) {
  const fetched = epgTimelineBounds(nowSeconds);
  const pageOffset = Math.max(
    0,
    Math.min(EPG_TIMELINE_MAX_PAGE_OFFSET, Number(epgTimeWindowPageOffset || 0))
  );

  if (pageOffset !== 0) {
    return fetched;
  }

  const visibleChannelIds = new Set(
    (Array.isArray(visibleChannels) ? visibleChannels : [])
      .map(frontendChannelId)
      .filter(Boolean)
  );

  let earliestCurrentStart = 0;
  (Array.isArray(events) ? events : []).forEach(event => {
    const channelId = frontendEventChannelId(event);
    if (!visibleChannelIds.has(channelId)) return;

    const start = parseFrontendEventEpoch(
      firstValue(event, ['startTime', 'start', 'beginTime'], '')
    );
    const end = frontendEventEnd(event, start);
    if (!(start > 0 && end > nowSeconds && start <= nowSeconds)) return;

    if (earliestCurrentStart === 0 || start < earliestCurrentStart) {
      earliestCurrentStart = start;
    }
  });

  const minimumContextStart =
    nowSeconds - EPG_TIMELINE_MIN_CONTEXT_BEFORE_SECONDS;
  const maximumContextStart =
    nowSeconds - EPG_TIMELINE_CONTEXT_BEFORE_SECONDS;
  const desiredStart = earliestCurrentStart > 0
    ? Math.min(earliestCurrentStart, minimumContextStart)
    : minimumContextStart;
  const start = Math.max(maximumContextStart, desiredStart);

  return {
    start,
    end: start + EPG_TIMELINE_VISIBLE_SECONDS,
    duration: EPG_TIMELINE_VISIBLE_SECONDS
  };
}

function epgTimelineCurrentWindowEvents(events, nowSeconds) {
  if (Number(epgTimeWindowPageOffset || 0) !== 0) {
    return Array.isArray(events) ? events : [];
  }

  return (Array.isArray(events) ? events : []).filter(event => {
    const start = parseFrontendEventEpoch(
      firstValue(event, ['startTime', 'start', 'beginTime'], '')
    );
    const end = frontendEventEnd(event, start);
    return end > nowSeconds;
  });
}

function epgTimelinePercent(epochSeconds, bounds) {
  return ((epochSeconds - bounds.start) / bounds.duration) * 100;
}

function epgEventPositionForBounds(entry, bounds) {
  const visibleStart = Math.max(entry.start, bounds.start);
  const visibleEnd = Math.min(entry.end, bounds.end);

  if (visibleEnd <= visibleStart) {
    return null;
  }

  const left = epgTimelinePercent(visibleStart, bounds);
  const width = ((visibleEnd - visibleStart) / bounds.duration) * 100;

  return {
    left,
    width,
    startsBeforeWindow: entry.start < bounds.start,
    endsAfterWindow: entry.end > bounds.end
  };
}

function appendEpgTimelineTicks(track, bounds, withLabels) {
  const firstTick = Math.ceil(bounds.start / EPG_TIMELINE_TICK_SECONDS)
    * EPG_TIMELINE_TICK_SECONDS;
  for (let tick = firstTick; tick <= bounds.end; tick += EPG_TIMELINE_TICK_SECONDS) {
    const left = epgTimelinePercent(tick, bounds);

    const line = document.createElement('div');
    line.className = 'epg-time-grid-line';
    line.style.left = left.toFixed(3) + '%';
    track.appendChild(line);

    if (withLabels) {
      const label = addText(document.createElement('span'), formatEpgClockFromEpoch(tick));
      label.className = 'epg-time-grid-label';
      label.style.left = left.toFixed(3) + '%';
      track.appendChild(label);
    }
  }
}

function appendEpgNowLine(track, bounds, nowSeconds, withLabel) {
  if (nowSeconds < bounds.start || nowSeconds > bounds.end) {
    return;
  }

  const line = document.createElement('div');
  line.className = 'epg-now-line';
  line.style.left = epgTimelinePercent(nowSeconds, bounds).toFixed(3) + '%';

  if (withLabel) {
    const label = addText(document.createElement('span'), 'Jetzt ' + formatEpgClockFromEpoch(nowSeconds));
    label.className = 'epg-now-line-label';
    line.appendChild(label);
  }

  track.appendChild(line);
}

function appendEpgVerticalTimelineTicks(track, bounds, withLabels) {
  const firstTick = Math.ceil(bounds.start / EPG_TIMELINE_TICK_SECONDS)
    * EPG_TIMELINE_TICK_SECONDS;
  for (let tick = firstTick; tick <= bounds.end; tick += EPG_TIMELINE_TICK_SECONDS) {
    const top = epgTimelinePercent(tick, bounds);

    const line = document.createElement('div');
    line.className = 'epg-vertical-grid-line';
    line.style.top = top.toFixed(3) + '%';
    track.appendChild(line);

    if (withLabels) {
      const label = addText(document.createElement('span'), formatEpgClockFromEpoch(tick));
      label.className = 'epg-vertical-grid-label';
      label.style.top = top.toFixed(3) + '%';
      track.appendChild(label);
    }
  }
}

function appendEpgVerticalNowLine(track, bounds, nowSeconds, withLabel) {
  if (nowSeconds < bounds.start || nowSeconds > bounds.end) {
    return;
  }

  const line = document.createElement('div');
  line.className = 'epg-vertical-now-line';
  line.style.top = epgTimelinePercent(nowSeconds, bounds).toFixed(3) + '%';

  if (withLabel) {
    const label = addText(document.createElement('span'), 'Jetzt ' + formatEpgClockFromEpoch(nowSeconds));
    label.className = 'epg-vertical-now-line-label';
    line.appendChild(label);
  }

  track.appendChild(line);
}

function createEpgVerticalChannelHeader(channel, index) {
  const header = document.createElement('div');
  header.className = 'epg-vertical-channel-header';

  const channelTitleText = epgChannelTitle(channel, epgChannelOffset + index);
  const channelId = firstValue(channel, ['channelId', 'id', 'nativeId'], '');

  if (typeof createChannelLogoElement === 'function') {
    const logo = createChannelLogoElement(channelTitleText, channelId);
    logo.classList.add('epg-channel-logo');
    header.appendChild(logo);
  }

  const title = addText(document.createElement('h3'), channelTitleText);
  header.appendChild(title);

  return header;
}



function epgVerticalColumnTemplate(visibleChannelCount) {
  const channelCount = Math.max(Number(visibleChannelCount) || 0, 1);

  if (typeof window !== 'undefined' &&
      typeof window.matchMedia === 'function' &&
      window.matchMedia('(max-width: 720px)').matches) {
    return '3rem repeat(' + String(channelCount) + ', minmax(calc(100vw - 5.2rem), calc(100vw - 5.2rem)))';
  }

  return '5.8rem repeat(' + String(channelCount) + ', minmax(13rem, 1fr))';
}

function enableEpgDragPan(surface, horizontalTarget, options) {
  if (!surface || !horizontalTarget) {
    return;
  }

  const config = options || {};
  const classTarget = config.classTarget || surface;
  const threshold = 14;

  let pointerActive = false;
  let dragging = false;
  let startX = 0;
  let startY = 0;
  let startScrollLeft = 0;
  let startWindowScrollY = 0;

  const addDraggingClass = () => {
    surface.classList.add('dragging');
    horizontalTarget.classList.add('dragging');
    classTarget.classList.add('dragging');
  };

  const removeDraggingClass = () => {
    surface.classList.remove('dragging');
    horizontalTarget.classList.remove('dragging');
    classTarget.classList.remove('dragging');
  };

  const endDrag = () => {
    if (dragging) {
      epgSuppressClickUntil = Date.now() + 250;
    }

    pointerActive = false;
    dragging = false;
    removeDraggingClass();
  };

  surface.addEventListener('pointerdown', event => {
    if (event.button !== undefined && event.button !== 0) {
      return;
    }

    pointerActive = true;
    dragging = false;
    startX = event.clientX;
    startY = event.clientY;
    startScrollLeft = horizontalTarget.scrollLeft;
    startWindowScrollY = window.scrollY || window.pageYOffset || 0;
  });

  surface.addEventListener('pointermove', event => {
    if (!pointerActive) {
      return;
    }

    const deltaX = event.clientX - startX;
    const deltaY = event.clientY - startY;

    if (!dragging && Math.hypot(deltaX, deltaY) < threshold) {
      return;
    }

    if (!dragging) {
      dragging = true;
      addDraggingClass();
    }

    horizontalTarget.scrollLeft = startScrollLeft - deltaX;

    if (config.verticalWindow !== false) {
      window.scrollTo(window.scrollX || window.pageXOffset || 0, startWindowScrollY - deltaY);
    }

    event.preventDefault();
  });

  surface.addEventListener('pointerup', endDrag);
  surface.addEventListener('pointercancel', endDrag);
  surface.addEventListener('pointerleave', endDrag);
}


function enableEpgVerticalHorizontalScroll(grid, topScroller, scrollContent, dragSurface) {
  const inner = topScroller.firstElementChild;
  let syncing = false;

  const updateTopScrollerWidth = () => {
    if (!inner) {
      return;
    }

    const width = Math.max(scrollContent.scrollWidth, scrollContent.clientWidth);
    inner.style.width = String(width) + 'px';
  };

  const syncFromTop = () => {
    if (syncing) {
      return;
    }

    syncing = true;
    scrollContent.scrollLeft = topScroller.scrollLeft;
    syncing = false;
  };

  const syncFromContent = () => {
    if (syncing) {
      return;
    }

    syncing = true;
    topScroller.scrollLeft = scrollContent.scrollLeft;
    syncing = false;
  };

  topScroller.addEventListener('scroll', syncFromTop, { passive: true });
  scrollContent.addEventListener('scroll', syncFromContent, { passive: true });

  const setDragging = (surface, enabled) => {
    surface.classList.toggle('dragging', enabled);
    topScroller.classList.toggle('dragging', enabled);
    scrollContent.classList.toggle('dragging', enabled);
    grid.classList.toggle('dragging', enabled);
  };

  const bindHorizontalDrag = surface => {
    if (!surface || surface.dataset.epgVerticalHorizontalDragBound === 'true') {
      return;
    }

    surface.dataset.epgVerticalHorizontalDragBound = 'true';

    let pointerActive = false;
    let dragging = false;
    let startX = 0;
    let startScrollLeft = 0;

    const endDrag = () => {
      if (dragging) {
        epgSuppressClickUntil = Date.now() + 260;
      }

      pointerActive = false;
      dragging = false;
      setDragging(surface, false);
    };

    surface.addEventListener('pointerdown', event => {
      if (event.button !== undefined && event.button !== 0) {
        return;
      }

      pointerActive = true;
      dragging = false;
      startX = event.clientX;
      startScrollLeft = scrollContent.scrollLeft;
    });

    surface.addEventListener('pointermove', event => {
      if (!pointerActive) {
        return;
      }

      const deltaX = event.clientX - startX;

      if (!dragging && Math.abs(deltaX) < 7) {
        return;
      }

      if (!dragging) {
        dragging = true;
        setDragging(surface, true);

        if (surface.setPointerCapture && event.pointerId !== undefined) {
          surface.setPointerCapture(event.pointerId);
        }
      }

      scrollContent.scrollLeft = startScrollLeft - deltaX;
      topScroller.scrollLeft = scrollContent.scrollLeft;
      event.preventDefault();
    }, { passive: false });

    surface.addEventListener('pointerup', endDrag);
    surface.addEventListener('pointercancel', endDrag);
    surface.addEventListener('pointerleave', endDrag);
  };

  const bindTwoAxisDrag = surface => {
    if (!surface || surface.dataset.epgVerticalTwoAxisDragBound === 'true') {
      return;
    }

    surface.dataset.epgVerticalTwoAxisDragBound = 'true';

    let pointerActive = false;
    let dragging = false;
    let startX = 0;
    let startY = 0;
    let startScrollLeft = 0;
    let startScrollTop = 0;

    const endDrag = () => {
      if (dragging) {
        epgSuppressClickUntil = Date.now() + 260;
      }

      pointerActive = false;
      dragging = false;
      setDragging(surface, false);
    };

    surface.addEventListener('pointerdown', event => {
      if (event.button !== undefined && event.button !== 0) {
        return;
      }

      pointerActive = true;
      dragging = false;
      startX = event.clientX;
      startY = event.clientY;
      startScrollLeft = scrollContent.scrollLeft;
      startScrollTop = scrollContent.scrollTop;
    });

    surface.addEventListener('pointermove', event => {
      if (!pointerActive) {
        return;
      }

      const deltaX = event.clientX - startX;
      const deltaY = event.clientY - startY;

      if (!dragging && Math.hypot(deltaX, deltaY) < 7) {
        return;
      }

      if (!dragging) {
        dragging = true;
        setDragging(surface, true);

        if (surface.setPointerCapture && event.pointerId !== undefined) {
          surface.setPointerCapture(event.pointerId);
        }
      }

      scrollContent.scrollLeft = startScrollLeft - deltaX;
      scrollContent.scrollTop = startScrollTop - deltaY;
      topScroller.scrollLeft = scrollContent.scrollLeft;
      event.preventDefault();
    }, { passive: false });

    surface.addEventListener('pointerup', endDrag);
    surface.addEventListener('pointercancel', endDrag);
    surface.addEventListener('pointerleave', endDrag);
  };

  bindHorizontalDrag(topScroller);
  bindHorizontalDrag(dragSurface);
  bindTwoAxisDrag(scrollContent);

  requestAnimationFrame(updateTopScrollerWidth);
  setTimeout(updateTopScrollerWidth, 120);

  if (typeof ResizeObserver === 'function') {
    const observer = new ResizeObserver(updateTopScrollerWidth);
    observer.observe(grid);
    observer.observe(scrollContent);
  } else {
    window.addEventListener('resize', updateTopScrollerWidth);
  }
}


function createEpgVerticalTimeGrid(visibleChannels, eventIndex, bounds, nowSeconds) {
  const grid = document.createElement('section');
  grid.className = 'epg-vertical-time-grid';

  const dragHint = addText(
    document.createElement('p'),
    'Kanäle ziehen: Scrollbalken oder Kanalreihe mit gedrückter Maustaste nach links/rechts schieben.'
  );
  dragHint.className = 'epg-vertical-drag-hint';

  const topScroller = document.createElement('div');
  topScroller.className = 'epg-vertical-channel-scrollbar';
  topScroller.setAttribute('aria-label', 'Kanäle horizontal verschieben');
  topScroller.title = 'Kanäle mit gedrückter Maustaste horizontal verschieben.';

  const topScrollerInner = document.createElement('div');
  topScrollerInner.className = 'epg-vertical-channel-scrollbar-inner';
  topScroller.appendChild(topScrollerInner);

  const scrollContent = document.createElement('div');
  scrollContent.className = 'epg-vertical-scroll-content';
  scrollContent.setAttribute('role', 'region');
  scrollContent.setAttribute('aria-label', 'Vertikale EPG-Zeitansicht horizontal und vertikal verschieben');
  scrollContent.title = 'Zeitansicht mit gedrückter Maustaste verschieben.';

  const columnTemplate = epgVerticalColumnTemplate(visibleChannels.length);

  const headerRow = document.createElement('div');
  headerRow.className = 'epg-vertical-header-row';
  headerRow.style.gridTemplateColumns = columnTemplate;
  headerRow.title = 'Kanalreihe mit gedrückter Maustaste nach links oder rechts verschieben.';

  const corner = addText(document.createElement('div'), 'Zeit');
  corner.className = 'epg-vertical-corner';
  headerRow.appendChild(corner);

  visibleChannels.forEach((channel, index) => {
    headerRow.appendChild(createEpgVerticalChannelHeader(channel, index));
  });

  scrollContent.appendChild(headerRow);

  const body = document.createElement('div');
  body.className = 'epg-vertical-body';
  body.style.gridTemplateColumns = columnTemplate;

  const timeTrack = document.createElement('div');
  timeTrack.className = 'epg-vertical-time-track';
  appendEpgVerticalTimelineTicks(timeTrack, bounds, true);
  appendEpgVerticalNowLine(timeTrack, bounds, nowSeconds, true);
  body.appendChild(timeTrack);

  visibleChannels.forEach(channel => {
    const track = document.createElement('div');
    track.className = 'epg-vertical-channel-track';
    appendEpgVerticalTimelineTicks(track, bounds, false);
    appendEpgVerticalNowLine(track, bounds, nowSeconds, false);

    const channelEvents = epgIndexedEventsForChannel(eventIndex, channel);
    let renderedEvents = 0;

    channelEvents.forEach(entry => {
      const position = epgEventPositionForBounds(entry, bounds);

      if (!position) {
        return;
      }

      const card = createEpgEventCard(entry, channel);
      card.classList.add('epg-vertical-time-event');

      if (position.startsBeforeWindow) {
        card.classList.add('starts-before-window');
      }
      if (position.endsAfterWindow) {
        card.classList.add('ends-after-window');
      }

      card.style.top = position.left.toFixed(3) + '%';
      card.style.height = position.width.toFixed(3) + '%';
      card.title = epgEventTitle(entry.event)
        + ' · ' + (new Date(entry.start * 1000).toLocaleDateString('de-DE', { weekday: 'short', day: '2-digit', month: '2-digit' }) + ' ' + formatEpgClockFromEpoch(entry.start)
        + '–' + formatEpgClockFromEpoch(entry.end));

      track.appendChild(card);
      renderedEvents += 1;
    });

    if (renderedEvents === 0) {
      const empty = addText(document.createElement('p'), 'Kein EPG im sichtbaren Zeitfenster.');
      empty.className = 'epg-empty-channel epg-vertical-empty';
      track.appendChild(empty);
    }

    body.appendChild(track);
  });

  scrollContent.appendChild(body);

  grid.appendChild(dragHint);
  grid.appendChild(topScroller);
  grid.appendChild(scrollContent);

  enableEpgVerticalHorizontalScroll(grid, topScroller, scrollContent, headerRow);

  return grid;
}

function appendEpgSidebarLine(parent, label, value) {
  const line = document.createElement('div');
  line.className = 'epg-sidebar-line';

  const key = addText(document.createElement('span'), label);
  key.className = 'epg-sidebar-label';

  const val = addText(document.createElement('strong'), String(value));
  val.className = 'epg-sidebar-value';

  line.appendChild(key);
  line.appendChild(val);
  parent.appendChild(line);
}

function renderEpgSidebar(channelData, eventData) {
  (void channelData);
  (void eventData);

  const aside = document.createElement('aside');
  aside.className = 'epg-sidebar epg-detail-sidebar';

  const detailHolder = document.createElement('div');
  detailHolder.className = 'epg-side-detail';
  detailHolder.dataset.epgSideDetail = 'true';

  aside.appendChild(detailHolder);

  return aside;
}

function renderEpgWorkbench(list, channelData, eventData) {
  if (epgTimelinePreserveSidebar) {
    const main = detailDataElement.querySelector('.epg-workbench-main');
    if (main) {
      main.replaceChildren(list);
      return;
    }
  }
  const workbench = document.createElement('section');
  workbench.className = 'epg-workbench';

  const main = document.createElement('div');
  main.className = 'epg-workbench-main';
  main.appendChild(list);

  workbench.appendChild(main);
  workbench.appendChild(renderEpgSidebar(channelData, eventData));

  detailDataElement.appendChild(workbench);
  renderEpgSideDetail();
  alignEpgSideDetailToSource(null);
}

function epgCurrentEntryForChannel(channelEvents, nowSeconds) {
  return channelEvents
    .find(entry => entry.start <= nowSeconds && nowSeconds < entry.end) || null;
}

function epgNextEntryForChannel(channelEvents, nowSeconds) {
  return channelEvents
    .find(entry => entry.start > nowSeconds) || null;
}

function epgProgramProgressPercent(entry, nowSeconds) {
  if (!entry || entry.end <= entry.start) {
    return 0;
  }

  const value = ((nowSeconds - entry.start) / (entry.end - entry.start)) * 100;
  return Math.max(0, Math.min(100, value));
}

function createEpgProgramChannelHeader(channel, index) {
  const header = document.createElement('div');
  header.className = 'epg-program-channel';

  const channelTitleText = epgChannelTitle(channel, epgChannelOffset + index);
  const channelId = firstValue(channel, ['channelId', 'id', 'nativeId'], '');

  if (typeof createChannelLogoElement === 'function') {
    const logo = createChannelLogoElement(channelTitleText, channelId);
    logo.classList.add('epg-channel-logo');
    header.appendChild(logo);
  }

  const title = addText(document.createElement('h3'), channelTitleText);
  header.appendChild(title);

  return header;
}

function createEpgProgramEmpty(text) {
  const empty = addText(document.createElement('p'), text);
  empty.className = 'epg-program-empty';
  return empty;
}

function createEpgProgramEventButton(entry, channel, label, nowSeconds) {
  if (!entry) {
    return createEpgProgramEmpty(label + ': keine Sendung gefunden.');
  }

  const button = document.createElement('button');
  button.type = 'button';
  button.className = 'epg-program-event';
  button.setAttribute('aria-label', 'EPG Details für ' + epgEventTitle(entry.event) + ' öffnen');

  const labelElement = addText(document.createElement('div'), label);
  labelElement.className = 'epg-program-label';
  button.appendChild(labelElement);

  const time = addText(
    document.createElement('div'),
    (new Date(entry.start * 1000).toLocaleDateString('de-DE', { weekday: 'short', day: '2-digit', month: '2-digit' }) + ' ' + formatEpgClockFromEpoch(entry.start) + '–' + formatEpgClockFromEpoch(entry.end))
  );
  time.className = 'epg-event-time';
  button.appendChild(time);

  const title = addText(document.createElement('div'), epgEventTitle(entry.event));
  title.className = 'epg-event-title';
  button.appendChild(title);

  const subtitle = epgEventSubtitle(entry.event);
  if (subtitle !== '') {
    const subtitleElement = addText(document.createElement('div'), subtitle);
    subtitleElement.className = 'epg-event-subtitle';
    button.appendChild(subtitleElement);
  }

  if (entry.start <= nowSeconds && nowSeconds < entry.end) {
    button.classList.add('current');

    const progress = document.createElement('div');
    progress.className = 'epg-program-progress';

    const bar = document.createElement('div');
    bar.className = 'epg-program-progress-bar';
    bar.style.width = epgProgramProgressPercent(entry, nowSeconds).toFixed(1) + '%';

    progress.appendChild(bar);
    button.appendChild(progress);

    const remainingMinutes = Math.max(0, Math.ceil((entry.end - nowSeconds) / 60));
    const remaining = addText(document.createElement('div'), 'endet in ' + String(remainingMinutes) + ' min');
    remaining.className = 'epg-program-remaining';
    button.appendChild(remaining);
  } else {
    button.classList.add('next');
  }

  button.addEventListener('click', clickEvent => {
    if (Date.now() < epgSuppressClickUntil) {
      clickEvent.preventDefault();
      return;
    }

    renderEpgEventDetail(entry.event, channel, clickEvent.currentTarget);
  });
  return button;
}

function createEpgProgramCard(channel, index, channelEvents, nowSeconds, viewMode) {
  const card = document.createElement('article');
  card.className = 'epg-program-card';

  card.appendChild(createEpgProgramChannelHeader(channel, index));

  const body = document.createElement('div');
  body.className = 'epg-program-events';

  const current = epgCurrentEntryForChannel(channelEvents, nowSeconds);
  const next = epgNextEntryForChannel(channelEvents, nowSeconds);

  if (viewMode === 'live') {
    body.appendChild(createEpgProgramEventButton(current, channel, 'läuft jetzt', nowSeconds));
    body.appendChild(createEpgProgramEventButton(next, channel, 'als nächstes', nowSeconds));
  } else if (viewMode === 'now') {
    body.appendChild(createEpgProgramEventButton(current, channel, 'läuft jetzt', nowSeconds));
  } else if (viewMode === 'next') {
    body.appendChild(createEpgProgramEventButton(next, channel, 'als nächstes', nowSeconds));
  }

  card.appendChild(body);
  return card;
}

function createEpgProgramViewGrid(visibleChannels, eventIndex, nowSeconds, viewMode) {
  const grid = document.createElement('section');
  grid.className = 'epg-program-grid epg-program-grid-' + viewMode;

  visibleChannels.forEach((channel, index) => {
    const channelEvents = epgIndexedEventsForChannel(eventIndex, channel);
    grid.appendChild(createEpgProgramCard(channel, index, channelEvents, nowSeconds, viewMode));
  });

  return grid;
}

function epgIsMobileViewport() {
  return typeof window !== 'undefined'
    && typeof window.matchMedia === 'function'
    && window.matchMedia('(max-width: 720px)').matches;
}

function epgTimeAxisViewIsSelected() {
  return epgProgramView === 'horizontal' || epgProgramView === 'vertical';
}

function renderEpgTimeView(channelData, eventData) {
  const mobileEpgViewport = epgIsMobileViewport();

  if (mobileEpgViewport && epgTimeAxisViewIsSelected()) {
    epgProgramView = 'live';
    epgTimeAxisMode = 'horizontal';
  }

  const channels = listFromResponse(channelData, 'channels');
  const events = listFromResponse(eventData, 'events');
  const nowSeconds = Math.floor(Date.now() / 1000);

  if (isMobileEpgLayout() && epgProgramView === 'horizontal') {
    epgProgramView = 'live';
    epgTimeAxisMode = 'horizontal';
  }

  const limit = Math.max(1, EPG_VISIBLE_CHANNEL_LIMIT);
  epgChannelOffset = epgChannelPageOffset(channels.length, epgChannelOffset, limit);
  const visibleChannels = channels.slice(epgChannelOffset, epgChannelOffset + limit);
  const bounds = epgTimelineDisplayBounds(nowSeconds, visibleChannels, events);
  const visibleEvents = epgTimelineCurrentWindowEvents(events, nowSeconds);
  const visibleEventIndex = buildEpgVisibleEventIndex(
    visibleChannels,
    visibleEvents,
    bounds
  );

  if (!epgTimelinePreserveSidebar) detailDataElement.replaceChildren();

  const list = document.createElement('section');
  list.className = 'list epg-timeline-module';

  const header = document.createElement('article');
  header.className = 'module-placeholder epg-timeline-intro';
  header.appendChild(addText(document.createElement('h3'), 'EPG Zeitleiste'));

  const rangeText = channels.length === 0
    ? 'Keine Kanäle gefunden.'
    : 'Zeige Kanäle ' + String(epgChannelOffset + 1) + '–' + String(epgChannelOffset + visibleChannels.length) + ' von ' + String(channels.length) + '.';

  const windowText = new Date(bounds.start * 1000).toLocaleDateString('de-DE', {
    weekday: 'short',
    day: '2-digit',
    month: '2-digit'
  }) + ' ' + formatEpgClockFromEpoch(bounds.start) + '–' + formatEpgClockFromEpoch(bounds.end);

  const nowText = new Date(nowSeconds * 1000).toLocaleDateString('de-DE', {
    weekday: 'short',
    day: '2-digit',
    month: '2-digit'
  }) + ' ' + formatEpgClockFromEpoch(nowSeconds);

  header.appendChild(addText(
    document.createElement('p'),
    rangeText
      + ' Zeitfenster: ' + windowText
      + ' · Jetzt: ' + nowText
      + ' · Quelle: ' + String(eventData.__source || 'cache')
      + ' · Events geladen: ' + String(events.length) + '.'
  ));

  const cacheStatus = addText(document.createElement('p'), epgWarmCacheStatus);
  cacheStatus.className = 'epg-cache-status';
  cacheStatus.dataset.epgCacheStatus = 'true';
  header.appendChild(cacheStatus);

  if (isMobileEpgLayout()) {
    const mobileHint = addText(
      document.createElement('p'),
      'Mobile Ansicht: Zeitachsen sind deaktiviert. Sendung antippen, die Kachel klappt mit Details auf.'
    );
    mobileHint.className = 'epg-mobile-mode-note';
    header.appendChild(mobileHint);
  }

  const modeRow = document.createElement('div');
  modeRow.className = 'epg-view-toggle';

  const rerenderOrLoadEpgTimeline = () => {
    if (currentChannels && currentEvents) {
      renderEpgTimeView(currentChannels, currentEvents);
      return;
    }

    loadEpgTimeline();
  };

  const switchToEpgProgramView = (programView) => {
    epgTimelineMode = 'time';
    epgProgramView = programView;
    epgTimeWindowPageOffset = 0;
    loadEpgTimeline();
  };

  const switchToEpgTimeWindow = (pageOffset) => {
    epgTimeWindowPageOffset = pageOffset;

    if (pageOffset === 1 && (epgProgramView === 'live' || epgProgramView === 'now' || epgProgramView === 'next')) {
      epgProgramView = 'horizontal';
      epgTimeAxisMode = 'horizontal';
    }

    loadEpgTimeline();
  };

  const moveEpgChannelWindow = (delta) => {
    epgChannelOffset = epgChannelPageOffset(channels.length, epgChannelOffset + delta, limit);
    selectedEpgDetail = null;
    loadEpgTimeline();
  };

  const timeView = document.createElement('button');
  timeView.type = 'button';
  timeView.className = 'epg-view-button ' + (epgProgramView === 'horizontal' ? 'active' : '');
  timeView.classList.add('epg-desktop-only');
  timeView.textContent = 'Zeit horizontal · Zeitachse oben';
  timeView.addEventListener('click', () => {
    epgTimelineMode = 'time';
    epgProgramView = 'horizontal';
    epgTimeAxisMode = 'horizontal';
    rerenderOrLoadEpgTimeline();
  });

  const verticalTimeView = document.createElement('button');
  verticalTimeView.type = 'button';
  verticalTimeView.className = 'epg-view-button ' + (epgProgramView === 'vertical' ? 'active' : '');
  verticalTimeView.classList.add('epg-desktop-only');
  verticalTimeView.textContent = 'Zeit vertikal · Kanäle oben';
  verticalTimeView.addEventListener('click', () => {
    epgTimelineMode = 'time';
    epgProgramView = 'vertical';
    epgTimeAxisMode = 'vertical';
    rerenderOrLoadEpgTimeline();
  });

  const liveView = document.createElement('button');
  liveView.type = 'button';
  liveView.className = 'epg-view-button ' + (epgProgramView === 'live' ? 'active' : '');
  liveView.textContent = 'Live-Liste';
  liveView.addEventListener('click', () => {
    switchToEpgProgramView('live');
  });

  const nowView = document.createElement('button');
  nowView.type = 'button';
  nowView.className = 'epg-view-button ' + (epgProgramView === 'now' ? 'active' : '');
  nowView.textContent = 'Läuft jetzt';
  nowView.addEventListener('click', () => {
    switchToEpgProgramView('now');
  });

  const nextView = document.createElement('button');
  nextView.type = 'button';
  nextView.className = 'epg-view-button ' + (epgProgramView === 'next' ? 'active' : '');
  nextView.textContent = 'Als nächstes';
  nextView.addEventListener('click', () => {
    switchToEpgProgramView('next');
  });

  if (!mobileEpgViewport) {
    modeRow.appendChild(timeView);
    modeRow.appendChild(verticalTimeView);
  }
  modeRow.appendChild(liveView);
  modeRow.appendChild(nowView);
  modeRow.appendChild(nextView);
  header.appendChild(modeRow);

  // Both navigation rows own the same page transition; the second row
  // avoids scrolling back across fifteen programme cards on mobile.
  const createEpgChannelPager = (atBottom = false) => {
    const pager = document.createElement('div');
    pager.className = 'epg-pager';
    if (atBottom) pager.classList.add('epg-pager-bottom');
    pager.hidden = channels.length <= limit;

    const previous = document.createElement('button');
    previous.type = 'button';
    previous.textContent = '← Vorherige Sender';
    previous.disabled = epgChannelOffset <= 0;
    previous.addEventListener('click', () => {
      moveEpgChannelWindow(-limit);
    });

    const next = document.createElement('button');
    next.type = 'button';
    next.textContent = 'Nächste Sender →';
    next.disabled = epgChannelOffset + limit >= channels.length;
    next.addEventListener('click', () => {
      moveEpgChannelWindow(limit);
    });

    pager.appendChild(previous);
    pager.appendChild(next);
    return pager;
  };
  header.appendChild(createEpgChannelPager());

  const timePager = document.createElement('div');
  timePager.className = 'epg-time-window-pager';
  timePager.classList.add('epg-desktop-only');

  const current24h = document.createElement('button');
  current24h.type = 'button';
  current24h.textContent = 'Aktuelle 24h';
  current24h.className = 'epg-view-button ' + (epgTimeWindowPageOffset === 0 ? 'active' : '');
  current24h.disabled = epgTimeWindowPageOffset === 0;
  current24h.addEventListener('click', () => {
    switchToEpgTimeWindow(0);
  });

  const next24h = document.createElement('button');
  next24h.type = 'button';
  next24h.textContent = 'Nächste 24h';
  next24h.className = 'epg-view-button ' + (epgTimeWindowPageOffset === 1 ? 'active' : '');
  next24h.disabled = epgTimeWindowPageOffset === 1;
  next24h.addEventListener('click', () => {
    switchToEpgTimeWindow(1);
  });

  timePager.appendChild(current24h);
  timePager.appendChild(next24h);
  header.appendChild(timePager);


  list.appendChild(header);

  if (visibleChannels.length === 0) {
    const empty = document.createElement('article');
    empty.className = 'module-placeholder';
    empty.appendChild(addText(document.createElement('h3'), 'Keine EPG-Kanäle'));
    empty.appendChild(addText(document.createElement('p'), 'Die Kanalliste ist leer oder der Offset liegt außerhalb der Kanalliste.'));
    list.appendChild(empty);
    renderEpgWorkbench(list, channelData, eventData);
    return;
  }

  if (epgProgramView === 'live' || epgProgramView === 'now' || epgProgramView === 'next') {
    const programGrid = createEpgProgramViewGrid(visibleChannels, visibleEventIndex, nowSeconds, epgProgramView);
    enableEpgDragPan(programGrid, programGrid, {
      classTarget: programGrid,
      verticalWindow: true
    });
    list.appendChild(programGrid);
    if (channels.length > limit) list.appendChild(createEpgChannelPager(true));
    renderEpgWorkbench(list, channelData, eventData);
    return;
  }

  if (epgProgramView === 'vertical' || epgTimeAxisMode === 'vertical') {
    const verticalGrid = createEpgVerticalTimeGrid(visibleChannels, visibleEventIndex, bounds, nowSeconds);
    list.appendChild(verticalGrid);
    if (channels.length > limit) list.appendChild(createEpgChannelPager(true));
    renderEpgWorkbench(list, channelData, eventData);
    return;
  }

  const grid = document.createElement('section');
  grid.className = 'epg-time-grid';

  const scaleRow = document.createElement('div');
  scaleRow.className = 'epg-time-scale-row';

  const scaleChannel = addText(document.createElement('div'), 'Kanal');
  scaleChannel.className = 'epg-time-scale-channel';
  scaleRow.appendChild(scaleChannel);

  const scaleTrack = document.createElement('div');
  scaleTrack.className = 'epg-time-scale-track';
  appendEpgTimelineTicks(scaleTrack, bounds, true);
  appendEpgNowLine(scaleTrack, bounds, nowSeconds, true);
  scaleRow.appendChild(scaleTrack);
  grid.appendChild(scaleRow);

  visibleChannels.forEach((channel, index) => {
    const row = document.createElement('article');
    row.className = 'epg-time-row';

    const channelHeader = document.createElement('div');
    channelHeader.className = 'epg-time-row-channel';

    const channelTitleText = epgChannelTitle(channel, epgChannelOffset + index);
    const channelId = firstValue(channel, ['channelId', 'id', 'nativeId'], '');

    if (typeof createChannelLogoElement === 'function') {
      const logo = createChannelLogoElement(channelTitleText, channelId);
      logo.classList.add('epg-channel-logo');
      channelHeader.appendChild(logo);
    }

    const channelTitle = addText(document.createElement('h3'), channelTitleText);
    channelHeader.appendChild(channelTitle);
    row.appendChild(channelHeader);

    const track = document.createElement('div');
    track.className = 'epg-time-row-track';
    appendEpgTimelineTicks(track, bounds, false);
    appendEpgNowLine(track, bounds, nowSeconds, false);

    const channelEvents = epgIndexedEventsForChannel(visibleEventIndex, channel);
    let renderedEvents = 0;

    channelEvents.forEach(entry => {
      const position = epgEventPositionForBounds(entry, bounds);

      if (!position) {
        return;
      }

      const card = createEpgEventCard(entry, channel);
      card.classList.add('epg-time-event');
      if (position.startsBeforeWindow) {
        card.classList.add('starts-before-window');
      }
      if (position.endsAfterWindow) {
        card.classList.add('ends-after-window');
      }

      card.style.left = position.left.toFixed(3) + '%';
      card.style.width = position.width.toFixed(3) + '%';
      card.title = epgEventTitle(entry.event)
        + ' · ' + (new Date(entry.start * 1000).toLocaleDateString('de-DE', { weekday: 'short', day: '2-digit', month: '2-digit' }) + ' ' + formatEpgClockFromEpoch(entry.start)
        + '–' + formatEpgClockFromEpoch(entry.end));

      track.appendChild(card);
      renderedEvents += 1;
    });

    if (renderedEvents === 0) {
      const empty = addText(document.createElement('p'), 'Kein EPG im sichtbaren Zeitfenster.');
      empty.className = 'epg-empty-channel epg-time-empty';
      track.appendChild(empty);
    }

    row.appendChild(track);
    grid.appendChild(row);
  });

  enableEpgDragPan(grid, grid, {
    classTarget: grid,
    verticalWindow: true
  });

  list.appendChild(grid);
  if (channels.length > limit) list.appendChild(createEpgChannelPager(true));
  renderEpgWorkbench(list, channelData, eventData);
}

function renderEpgTimelineModePlaceholder() {
  detailDataElement.replaceChildren();

  const list = document.createElement('section');
  list.className = 'list epg-timeline-module';

  const box = document.createElement('article');
  box.className = 'module-placeholder epg-timeline-preview';
  box.appendChild(addText(document.createElement('h3'), 'Timeline · 30 Kanäle'));
  box.appendChild(addText(
    document.createElement('p'),
    'Diese Ansicht kommt als nächster Schritt: Kanäle auf der Y-Achse, Zeit auf der X-Achse, 30 Kanäle pro Seite.'
  ));

  const back = document.createElement('button');
  back.type = 'button';
  back.textContent = 'Zur Zeitansicht zurück';
  back.addEventListener('click', () => {
    epgTimelineMode = 'time';
    if (currentChannels && currentEvents) {
      renderEpgTimeView(currentChannels, currentEvents);
      return;
    }
    loadEpgTimeline();
  });
  box.appendChild(back);

  list.appendChild(box);
  detailDataElement.appendChild(list);
}

function renderEpgTimelineLoading() {
  detailDataElement.replaceChildren();

  const box = document.createElement('section');
  box.className = 'module-placeholder epg-loading-box';

  box.appendChild(addText(document.createElement('h3'), 'EPG Zeitleiste'));
  box.appendChild(addText(
    document.createElement('p'),
    'Lade 24 Stunden EPG-Daten aus dem lokalen Daemon-Cache...'
  ));

  const progress = document.createElement('div');
  progress.className = 'epg-loading-progress';
  progress.setAttribute('role', 'progressbar');
  progress.setAttribute('aria-label', 'EPG wird geladen');

  const bar = document.createElement('div');
  bar.className = 'epg-loading-progress-bar';
  progress.appendChild(bar);

  box.appendChild(progress);

  const hint = addText(
    document.createElement('p'),
    'Kanäle und Sendungen werden lokal aus SQLite gelesen und danach im Browser gefiltert.'
  );
  hint.className = 'epg-loading-hint';
  box.appendChild(hint);

  detailDataElement.appendChild(box);
}

function selectedEpgBackendId() {
  if (selectedBackendId) {
    return selectedBackendId;
  }

  if (selectedBackend && selectedBackend.frontendSelector && selectedBackend.frontendSelector.id) {
    return selectedBackend.frontendSelector.id;
  }

  if (selectedBackend && selectedBackend.backendId) {
    return selectedBackend.backendId;
  }

  return 'default';
}

function updateEpgWarmCacheStatusText() {
  const status = detailDataElement.querySelector('[data-epg-cache-status]');
  if (status) {
    status.textContent = epgWarmCacheStatus;
  }
}

function epgWindowBounds() {
  const nowSeconds = Math.floor(Date.now() / 1000);
  const bounds = epgTimelineBounds(nowSeconds);

  return {
    from: bounds.start,
    // The rendered current-page start may move forward by up to the bounded
    // context interval. Fetch the same tail overlap so the visible 24-hour
    // projection never ends in an artificial cache gap.
    until: bounds.end + EPG_TIMELINE_CONTEXT_BEFORE_SECONDS
  };
}

function formatEpgCacheTimestamp(epochSeconds) {
  const value = Number(epochSeconds);

  if (!Number.isFinite(value) || value <= 0) {
    return '-';
  }

  return new Date(value * 1000).toLocaleTimeString('de-DE', {
    hour: '2-digit',
    minute: '2-digit',
    second: '2-digit'
  });
}

function formatEpgCacheDurationMs(durationMs) {
  const value = Number(durationMs);

  if (!Number.isFinite(value) || value <= 0) {
    return '-';
  }

  if (value < 1000) {
    return String(Math.round(value)) + 'ms';
  }

  return (value / 1000).toFixed(1).replace('.', ',') + 's';
}

function describeEpgCacheStatus(status, loadedEventCount) {
  if (!status) {
    return 'EPG-Cache-Status konnte nicht geladen werden.';
  }

  if (status.__statusError) {
    return 'EPG-Cache-Status konnte nicht geladen werden: ' + status.__statusError;
  }

  const eventCount = Number(status.eventCount || loadedEventCount || 0);
  const parts = [];

  parts.push(status.ready ? 'Cache bereit' : 'Cache noch leer');
  parts.push(String(eventCount) + ' Events in SQLite');

  if (status.lastRefreshKnown) {
    parts.push('letzter Warmup ' + formatEpgCacheTimestamp(status.lastRefreshFinishedAt));
    parts.push('Dauer ' + formatEpgCacheDurationMs(status.lastRefreshDurationMs));

    if (status.lastRefreshStored !== true) {
      parts.push('letzter Warmup nicht gespeichert');
    }
  } else {
    parts.push('noch kein Warmup seit Daemon-Start erfasst');
  }

  if (status.lastError) {
    parts.push('Fehler: ' + String(status.lastError));
  }

  return parts.join(' · ');
}

function fetchEpgCacheStatusForBackend(backendId) {
  const statusQuery = {
    backend: backendId,
    _: String(Date.now())
  };
  const clientApi = frontendPlatformClientApi();

  if (!clientApi || typeof clientApi.fetchClientEpgCacheStatus !== 'function') {
    return Promise.resolve({
      __statusError: 'Client API wrapper is not available'
    });
  }

  return clientApi.fetchClientEpgCacheStatus({
    query: statusQuery,
    cache: 'no-store'
  })
    .catch(error => ({
      __statusError: error.message
    }));
}

function listEventsFromEpgResponse(data) {
  return listFromResponse(data, 'events');
}


function visibleEpgChannelIds(visibleChannels) {
  const seen = new Set();
  const channelIds = [];

  visibleChannels.forEach(channel => {
    const channelId = frontendChannelId(channel);

    if (channelId === '' || seen.has(channelId)) {
      return;
    }

    seen.add(channelId);
    channelIds.push(channelId);
  });

  return channelIds;
}

function fetchCachedEpgWindowForVisibleChannels(visibleChannels) {
  const channelIds = visibleEpgChannelIds(visibleChannels);

  if (channelIds.length === 0) {
    return Promise.resolve({
      events: [],
      eventCount: 0,
      __source: 'empty-channel',
      __partialWindow: true,
      __debugUrl: 'keine sichtbaren Kanal-IDs'
    });
  }

  const backendId = selectedEpgBackendId();
  const bounds = epgWindowBounds();
  const clientApi = frontendPlatformClientApi();

  if (!clientApi || typeof clientApi.fetchClientEpgCacheWindow !== 'function') {
    return Promise.reject(new Error('Client API wrapper is not available'));
  }

  return clientApi.fetchClientEpgCacheWindow({
    query: {
      backend: backendId,
      channelIds: channelIds.join(','),
      fromTime: String(bounds.from),
      untilTime: String(bounds.until),
      limit: '0',
      _: String(Date.now())
    },
    cache: 'no-store'
  })
    .then(data => {
      data.__source = 'cache-visible-batch-24h';
      data.__partialWindow = true;
      data.__debugUrl = '1 sichtbare Kanal-Batch-Abfrage · Kanäle: ' + String(channelIds.length);
      return data;
    });
}

function fetchVisibleCachedEpgWindow(channelData) {
  const visibleChannels = visibleEpgChannelsFromData(channelData);

  if (visibleChannels.length === 0) {
    return Promise.resolve({
      events: [],
      eventCount: 0,
      __source: 'cache-empty',
      __partialWindow: true,
      __debugUrl: 'keine sichtbaren Kanäle'
    });
  }

  return fetchCachedEpgWindowForVisibleChannels(visibleChannels);
}

function fetchCachedOrLiveEpgWindow(channelData) {
  const backendId = selectedEpgBackendId();
  const statusRequest = fetchEpgCacheStatusForBackend(backendId);

  return Promise.all([fetchVisibleCachedEpgWindow(channelData), statusRequest])
    .then(([data, status]) => {
      data.__cacheStatus = status;
      return data;
    });
}

function applyEpgWindowStatus(data) {
  epgWarmCacheStatus = describeEpgCacheStatus(data.__cacheStatus, listEventsFromEpgResponse(data).length);
  updateEpgWarmCacheStatusText();
}

function epgChannelPageOffset(channelCount, requestedOffset, limit) {
  const size = Math.max(1, limit);
  const lastPage = Math.floor(Math.max(0, channelCount - 1) / size) * size;
  const requestedPage = Math.floor(Math.max(0, Number(requestedOffset) || 0) / size) * size;
  return Math.min(lastPage, requestedPage);
}

function visibleEpgChannelsFromData(channelData) {
  const channels = listFromResponse(channelData, 'channels');
  const limit = Math.max(1, EPG_VISIBLE_CHANNEL_LIMIT);
  // Fetch exactly the same page as the renderer, including a short last page.
  epgChannelOffset = epgChannelPageOffset(channels.length, epgChannelOffset, limit);
  return channels.slice(epgChannelOffset, epgChannelOffset + limit);
}

function loadEpgTimeline() {
  epgTimelinePendingDomains.clear();
  return readEpgTimeline(false, true);
}

function refreshEpgTimelineFromLive(domains) {
  if (!domains.has('events') && !domains.has('channels')) return;
  if (selectedModule !== 'epg') {
    // The next entry must not reuse a cache invalidated while another view
    // owns the mount.
    epgLoadedBackendId = '';
    return;
  }
  if (domains.has('channels')) epgTimelinePendingDomains.add('channels');
  epgTimelinePendingDomains.add('events');
  resumeEpgTimelineLive();
}

function resumeEpgTimelineLive() {
  if (!epgTimelinePendingDomains.size || epgTimelineRead ||
      !browserSessionFrontendActive || selectedModule !== 'epg' || document.hidden ||
      detailDataElement.querySelector('[data-epg-inline-detail="true"]')) return;
  const reloadChannels = epgTimelinePendingDomains.has('channels');
  epgTimelinePendingDomains.clear();
  return readEpgTimeline(true, reloadChannels);
}

function readEpgTimeline(background, reloadChannels) {
  const backend = selectedEpgBackendId();
  const retained = background && epgLoadedBackendId === backend && currentChannels &&
    currentEvents && detailDataElement.querySelector('.epg-workbench-main');
  const request = {};
  epgTimelineRead = request;
  const current = () => epgTimelineRead === request && browserSessionFrontendActive &&
    selectedModule === 'epg' && selectedEpgBackendId() === backend;
  const deferred = () => background && (document.hidden ||
    detailDataElement.querySelector('[data-epg-inline-detail="true"]'));
  const retainHint = () => {
    if (reloadChannels) epgTimelinePendingDomains.add('channels');
    epgTimelinePendingDomains.add('events');
  };
  if (!retained) renderEpgTimelineLoading();
  const clientApi = frontendPlatformClientApi();
  const readChannels = reloadChannels || epgLoadedBackendId !== backend || !currentChannels;
  return Promise.resolve().then(() => {
    if (!current()) return null;
    if (!readChannels) return currentChannels;
    if (!clientApi || typeof clientApi.fetchClientChannels !== 'function')
      throw new Error('Client API wrapper is not available');
    return clientApi.fetchClientChannels({query:{backend}, fullCatalog: true, cache: 'no-store'});
  }).then(channelData => {
    if (!channelData || !current()) return null;
    if (deferred()) { retainHint(); return null; }
    return fetchCachedOrLiveEpgWindow(channelData)
      .then(eventData => [channelData,eventData]);
  }).then(result => {
    if (!result || !current()) return;
    if (deferred()) { retainHint(); return; }
    const [channelData,eventData] = result;
    const changed = !retained ||
      JSON.stringify(listFromResponse(currentChannels,'channels')) !== JSON.stringify(listFromResponse(channelData,'channels')) ||
      JSON.stringify(listEventsFromEpgResponse(currentEvents)) !== JSON.stringify(listEventsFromEpgResponse(eventData));
    currentChannels = channelData;
    currentEvents = eventData;
    epgLoadedBackendId = backend;
    applyEpgWindowStatus(eventData);
    if (!changed) return;
    if (epgTimelineMode === 'timeline') {
      renderEpgTimelineModePlaceholder();
      return;
    }
    epgTimelinePreserveSidebar = Boolean(retained);
    try { renderEpgTimeView(channelData,eventData); }
    finally { epgTimelinePreserveSidebar = false; }
  }).catch(error => {
    if (!current()) return;
    if (retained) {
      epgWarmCacheStatus = 'EPG-Aktualisierung fehlgeschlagen · zuletzt geladener Stand: ' + error.message;
      updateEpgWarmCacheStatusText();
    } else {
      currentChannels = null;
      currentEvents = null;
      epgLoadedBackendId = '';
      renderModuleError('EPG Zeitleiste konnte nicht geladen werden', error);
    }
  }).finally(() => {
    if (epgTimelineRead !== request) return;
    epgTimelineRead = null;
    if (currentBackendEpgView(backend)) resumeEpgTimelineLive();
    else epgLoadedBackendId = '';
  });
}

function currentBackendEpgView(backend) {
  return browserSessionFrontendActive && selectedModule === 'epg' &&
    selectedEpgBackendId() === backend;
}

function renderEpgTimelinePlaceholder(data) {
  (void data);

  if (currentChannels && currentEvents) {
    if (typeof epgLoadedBackendId !== 'undefined' && epgLoadedBackendId !== selectedEpgBackendId()) {
      loadEpgTimeline();
      return;
    }

    if (epgTimelineMode === 'timeline') {
      renderEpgTimelineModePlaceholder();
      return;
    }

    renderEpgTimeView(currentChannels, currentEvents);
    resumeEpgTimelineLive();
    return;
  }

  loadEpgTimeline();
}

function renderModulePlaceholder(moduleName, data) {
  const countMap = {
    searchtimers: 0
  };
  const endpointMap = {
    searchtimers: '/api/searchtimers'
  };
  detailDataElement.replaceChildren();
  const box = document.createElement('section');
  box.className = 'module-placeholder';
  box.appendChild(addText(document.createElement('h3'), moduleLabels[moduleName] || moduleName));
  box.appendChild(addText(
    document.createElement('p'),
    'Modul vorbereitet. Aktueller Snapshot-Zähler: ' + String(countMap[moduleName] || 0) + '. Nächster Schritt: Liste aus ' + endpointMap[moduleName] + ' rendern.'
  ));
  detailDataElement.appendChild(box);
}

function renderModuleError(title, error) {
  detailDataElement.replaceChildren();
  const box = document.createElement('section');
  box.className = 'module-placeholder error';
  box.appendChild(addText(document.createElement('h3'), title));
  box.appendChild(addText(document.createElement('p'), error.message));
  detailDataElement.appendChild(box);
}

function renderModuleLoading(title, message) {
  detailDataElement.replaceChildren();
  const loading = document.createElement('section');
  loading.className = 'module-placeholder';
  loading.appendChild(addText(document.createElement('h3'), title));
  loading.appendChild(addText(document.createElement('p'), message));
  detailDataElement.appendChild(loading);
}

function loadChannels() {
  renderModuleLoading('Kanäle', 'Lade Kanalliste...');

  const backendId = selectedEpgBackendId();
  const channelQuery = {
    backend: backendId,
    _: String(Date.now())
  };
  const clientApi = frontendPlatformClientApi();

  if (!clientApi || typeof clientApi.fetchClientChannels !== 'function') {
    currentChannels = null;
    currentEvents = null;
    renderModuleError(
      'Kanalliste konnte nicht geladen werden',
      new Error('Client API wrapper is not available')
    );
    return;
  }

  clientApi.fetchClientChannels({
    query: channelQuery,
    fullCatalog: true,
    cache: 'no-store',
    credentials: 'same-origin'
  })
    .then(channelData => {
      currentChannels = channelData;
      currentEvents = null;

      renderChannelsThroughModule(channelData);

      return fetchCachedOrLiveEpgWindow(channelData)
        .then(eventData => {
          currentEvents = eventData;

          if (selectedModule !== 'channels' || selectedEpgBackendId() !== backendId) {
            return;
          }
          applyEpgWindowStatus(eventData);

          const enrichedChannelData = Array.isArray(channelData)
            ? { channels: channelData }
            : Object.assign({}, channelData);

          enrichedChannelData.events = listEventsFromEpgResponse(eventData);
          enrichedChannelData.__epgSource = String(eventData.__source || 'cache');
          enrichedChannelData.__epgDebugUrl = String(eventData.__debugUrl || '');

          renderChannelsThroughModule(enrichedChannelData);
        })
        .catch(error => {
          (void error);
          currentEvents = null;
        });
    })
    .catch(error => {
      currentChannels = null;
      currentEvents = null;

      detailDataElement.replaceChildren();

      const box = document.createElement('article');
      box.className = 'module-placeholder';
      box.appendChild(addText(document.createElement('h3'), 'Kanalliste konnte nicht geladen werden'));
      box.appendChild(addText(document.createElement('p'), error.message));
      box.appendChild(addText(document.createElement('p'), url));
      detailDataElement.appendChild(box);
    });
}

function loadTimers() {
  return loadTimerList(false);
}

function refreshTimersFromLive() {
  return loadTimerList(true);
}

function loadTimerList(background) {
  const backend = selectedEpgBackendId();
  if (background && timerReadInFlight && timerReadInFlight.backend === backend) {
    timerReadPending = true;
    return timerReadInFlight.promise;
  }
  const mount = frontendPlatformMountTarget('timers', detailDataElement);
  const retained = background && currentTimersBackendId === backend &&
    currentTimers !== null && mount.querySelector('.timer-module');
  if (!retained) renderModuleLoading('Timer', 'Lade aktuelle Timerliste direkt vom VDR...');

  const sequence = ++timerLoadSequence;
  const request = {backend, promise: null};
  timerReadInFlight = request;
  timerReadPending = false;
  const current = () => browserSessionFrontendActive &&
    selectedModule === 'timers' && selectedEpgBackendId() === backend &&
    sequence === timerLoadSequence;
  const notice = (error) => {
    const list = mount.querySelector('.timer-module');
    if (!list) return;
    const old = list.querySelector('.timer-refresh-status');
    if (!error) { if (old) old.remove(); return; }
    const status = old || document.createElement('p');
    status.className = 'timer-refresh-status error';
    status.setAttribute('role', 'status');
    status.textContent = 'Timerliste konnte nicht aktualisiert werden; zuletzt geladener Stand: ' + error.message;
    if (!old) list.appendChild(status);
  };
  const clientApi = frontendPlatformClientApi();
  request.promise = Promise.resolve().then(() => {
    if (!current()) return null;
    if (!clientApi || typeof clientApi.fetchClientTimers !== 'function')
      throw new Error('Client API wrapper is not available');
    return clientApi.fetchClientTimers({backendId: backend});
  }).then(data => {
    if (!data || !current()) return;
    const unchanged = retained &&
      JSON.stringify(listFromResponse(currentTimers, "timers")) === JSON.stringify(listFromResponse(data, "timers"));
    currentTimers = data;
    currentTimersBackendId = backend;
    if (!unchanged) renderTimersThroughModule(data, null);
    notice(null);
    return loadTimerConflictPanel(listFromResponse(data, "timers"));
  }).catch(error => {
    if (!current()) return;
    if (retained) notice(error);
    else {
      if (selectedModule !== 'timers' || selectedEpgBackendId() !== backend) return;
      currentTimers = null;
      currentTimersBackendId = '';
      renderModuleError('Timer konnten nicht geladen werden', error);
    }
  }).finally(() => {
    if (timerReadInFlight !== request) return;
    timerReadInFlight = null;
    if (timerReadPending && current()) refreshTimersFromLive();
  });
  return request.promise;
}

function configureSearchTimerBrowserContextBoundary() {
  const searchTimerBrowser = frontendPlatformModule('searchtimers', window.VdrSuiteSearchTimerBrowser);

  if (!searchTimerBrowser ||
      typeof searchTimerBrowser.configureContext !== 'function') {
    return;
  }

  searchTimerBrowser.configureContext({
    detailDataElement: frontendPlatformMountTarget('searchtimers', detailDataElement),
    helpers: window.VdrSuiteFrontendHelpers || null,
    getSelectedBackendId: selectedEpgBackendId,
    reload: function() { if (selectedModule === 'searchtimers') loadSearchTimers(); },
    onLiveRefreshAvailable: resumeSearchTimerLive
  });
}

function renderSearchTimersThroughModule(data) {
  configureSearchTimerBrowserContextBoundary();

  const searchTimerBrowser = frontendPlatformModule('searchtimers', window.VdrSuiteSearchTimerBrowser);

  if (!searchTimerBrowser || typeof searchTimerBrowser.renderList !== 'function') {
    throw new Error('Suchtimer browser module render API is not available');
  }

  return searchTimerBrowser.renderList(data);
}

let searchTimerLoadSequence = 0;
let searchTimerReadInFlight = null;
let searchTimerLivePending = false;
let currentSearchTimersBackendId = '';

function loadSearchTimers() {
  searchTimerLivePending = false;
  return readSearchTimerList(false);
}

function refreshSearchTimersFromLive() {
  if (selectedModule !== 'searchtimers') return;
  searchTimerLivePending = true;
  return resumeSearchTimerLive();
}

function searchTimerCanRefreshLive() {
  const module = frontendPlatformModule('searchtimers', window.VdrSuiteSearchTimerBrowser);
  return !module || typeof module.canRefreshLive !== 'function' || module.canRefreshLive();
}

function resumeSearchTimerLive() {
  if (!searchTimerLivePending || searchTimerReadInFlight || document.hidden ||
      !browserSessionFrontendActive || selectedModule !== 'searchtimers' ||
      !searchTimerCanRefreshLive()) return;
  searchTimerLivePending = false;
  return readSearchTimerList(true);
}

function readSearchTimerList(background) {
  const sequence = ++searchTimerLoadSequence;
  const backend = selectedEpgBackendId();
  const mount = frontendPlatformMountTarget('searchtimers', detailDataElement);
  const retained = background && currentSearchTimersBackendId === backend &&
    currentSearchTimers !== null && mount.querySelector('.searchtimer-module');
  if (!retained) renderModuleLoading('Suchtimer', 'Lade Suchtimer...');
  const request = {};
  searchTimerReadInFlight = request;
  const current = () => searchTimerReadInFlight === request &&
    sequence === searchTimerLoadSequence && browserSessionFrontendActive &&
    selectedModule === 'searchtimers' && backend === selectedEpgBackendId();
  const notice = error => {
    const list = mount.querySelector('.searchtimer-module');
    if (!list) return;
    const old = list.querySelector('.searchtimer-refresh-status');
    if (!error) { if (old) old.remove(); return; }
    const status = old || document.createElement('p');
    status.className = 'searchtimer-refresh-status error';
    status.setAttribute('role', 'status');
    status.textContent = 'Suchtimer konnten nicht aktualisiert werden; zuletzt geladener Stand: ' + error.message;
    if (!old) list.appendChild(status);
  };
  const clientApi = frontendPlatformClientApi();
  return Promise.resolve().then(() => {
    if (!current()) return null;
    if (!clientApi || typeof clientApi.fetchPublicSearchTimers !== 'function')
      throw new Error('Client API wrapper is not available');
    return clientApi.fetchPublicSearchTimers({backend});
  }).then(data => {
    if (!data || !current()) return;
    if (background && (document.hidden || !searchTimerCanRefreshLive())) {
      searchTimerLivePending = true;
      return;
    }
    const unchanged = retained &&
      JSON.stringify(listFromResponse(currentSearchTimers,'searchTimers')) ===
      JSON.stringify(listFromResponse(data,'searchTimers'));
    currentSearchTimers = data;
    currentSearchTimersBackendId = backend;
    if (!unchanged) renderSearchTimersThroughModule(data);
    notice(null);
  }).catch(error => {
    if (!current()) return;
    if (retained) notice(error);
    else {
      currentSearchTimers = null;
      currentSearchTimersBackendId = '';
      renderModuleError('Suchtimer konnten nicht geladen werden', error);
    }
  }).finally(() => {
    if (searchTimerReadInFlight !== request) return;
    searchTimerReadInFlight = null;
    if (browserSessionFrontendActive && selectedModule === 'searchtimers' &&
        selectedEpgBackendId() === backend) resumeSearchTimerLive();
  });
}

function appendSettingsLine(parent, label, value) {
  const row = document.createElement('div');
  row.className = 'settings-line';

  const labelElement = addText(document.createElement('span'), label);
  labelElement.className = 'settings-label';

  const valueElement = addText(document.createElement('strong'), value === undefined || value === null || value === '' ? '-' : String(value));
  valueElement.className = 'settings-value';

  row.appendChild(labelElement);
  row.appendChild(valueElement);
  parent.appendChild(row);
  return valueElement;
}

function settingsBoolean(value) {
  return value
    ? frontendTranslate('common.yes', 'ja')
    : frontendTranslate('common.no', 'nein');
}

function appendSettingsLanguageCard(parent) {
  const i18n = frontendI18n();
  const card = document.createElement('article');
  card.className = 'module-placeholder settings-card';
  card.appendChild(addText(
    document.createElement('h3'),
    frontendTranslate('settings.language', 'Sprache')
  ));
  card.appendChild(addText(
    document.createElement('p'),
    frontendTranslate(
      'settings.languageDescription',
      'Die Auswahl wird im Browser gespeichert. Weitere Module werden schrittweise auf Sprachdateien umgestellt.'
    )
  ));

  const label = document.createElement('label');
  label.className = 'settings-language-field';
  label.appendChild(addText(
    document.createElement('span'),
    frontendTranslate('settings.language', 'Sprache')
  ));

  const select = document.createElement('select');
  select.className = 'settings-language-select';

  [
    ['de', frontendTranslate('settings.languageGerman', 'Deutsch')],
    ['en', frontendTranslate('settings.languageEnglish', 'Englisch')]
  ].forEach(entry => {
    const option = document.createElement('option');
    option.value = entry[0];
    option.textContent = entry[1];
    select.appendChild(option);
  });

  select.value = i18n && typeof i18n.getLocale === 'function'
    ? i18n.getLocale()
    : 'de';

  const status = document.createElement('p');
  status.className = 'settings-language-status';
  status.setAttribute('role', 'status');
  status.setAttribute('aria-live', 'polite');

  select.addEventListener('change', () => {
    if (!i18n || typeof i18n.setLocale !== 'function') {
      return;
    }

    if (!i18n.setLocale(select.value)) {
      return;
    }

    status.textContent = frontendTranslate(
      'settings.languageReload',
      'Sprache wird angewendet …'
    );
    select.disabled = true;
    window.setTimeout(() => window.location.reload(), 80);
  });

  label.appendChild(select);
  card.appendChild(label);
  card.appendChild(status);
  parent.appendChild(card);
}

// Report only the identity of the running server, never the checkout or a
// guessed distribution/plugin version. Public API v1 is the existing owner.
function appendSettingsBuildIdentityCard(parent) {
  const card = document.createElement('article');
  card.className = 'module-placeholder settings-card settings-build-identity-card';
  card.appendChild(addText(document.createElement('h3'), 'Installierter VDR-Suite-Stand'));
  card.appendChild(addText(document.createElement('p'),
    'Kennung des laufenden Daemons (Public API v1). Eine Paketversion ist nicht automatisch eine Git-Commit-ID.'));
  const versionValue = appendSettingsLine(card, 'Server-Build', 'Wird geladen …');
  const apiValue = appendSettingsLine(card, 'Public API', 'Wird geladen …');
  parent.appendChild(card);

  const unavailable = function() {
    versionValue.textContent = 'Nicht verfügbar';
    apiValue.textContent = 'Nicht verfügbar';
  };
  const factory = window.VdrSuitePublicV1Client;
  if (!factory || typeof factory.createClient !== 'function') {
    unavailable();
    return Promise.resolve();
  }
  // Reuse the public reference client's normal session transport.
  return Promise.resolve().then(function() {
    return factory.createClient({credentials: 'same-origin'}).getApiRoot({
      credentials: 'same-origin', cache: 'no-store'
    });
  }).then(function(data) {
    if (!data || typeof data !== 'object') {
      unavailable();
      return;
    }
    const version = typeof data.serverVersion === 'string'
      ? data.serverVersion.trim() : '';
    const api = typeof data.apiVersion === 'string'
      ? data.apiVersion.trim() : '';
    versionValue.textContent = version ? version.slice(0, 128) : 'Nicht angegeben';
    apiValue.textContent = api ? api.slice(0, 32) : 'Nicht angegeben';
  }).catch(unavailable);
}

// Common native EPG readback, independent of any optional provider add-on.
let nativeGuideSettings = null;
function disposeNativeGuideSettings() {
  if (nativeGuideSettings) nativeGuideSettings.dispose();
  nativeGuideSettings = null;
}

// Browser-local DVB mapping evidence. No guide upload, provider inference,
// owner mutation or second server-side guide parser/worker is introduced.
const nativeDvbGuideId = id => typeof id === 'string' && /^[SCT][A-Za-z0-9.]*(-[0-9]+){3,4}$(?![\s\S])/.test(id);
const dvbXmltvKey = key => typeof key === 'string' && /^(?=.{1,128}$)[A-Za-z0-9_][A-Za-z0-9_.-]*(?:@[A-Za-z0-9_][A-Za-z0-9_.-]*)?$(?![\s\S])/.test(key);
function dvbGuideStamp(value) {
  const match = /^(\d{4})(\d{2})(\d{2})(\d{2})(\d{2})(\d{2}) ([+-])(\d{2})(\d{2})$/.exec(value || '');
  if (!match || match[0] !== value) return NaN;
  const [year, month, day, hour, minute, second] = match.slice(1,7).map(Number);
  const hh = Number(match[8]), mm = Number(match[9]);
  if (year < 1 || hh > 23 || mm > 59) return NaN;
  const date = new Date(0);
  date.setUTCFullYear(year, month-1, day);
  date.setUTCHours(hour, minute, second, 0);
  if (date.getUTCFullYear() !== year || date.getUTCMonth() !== month-1 ||
      date.getUTCDate() !== day || date.getUTCHours() !== hour ||
      date.getUTCMinutes() !== minute || date.getUTCSeconds() !== second) return NaN;
  const utc = date.getTime() - (match[7] === '+' ? 1 : -1)*(hh*60+mm)*60000;
  const utcYear = new Date(utc).getUTCFullYear();
  return utcYear >= 1 && utcYear <= 9999 ? utc : NaN;
}
async function readDvbGuideFile(file, signal, limit=64*1024*1024) {
  if (!file || file.size < 1 || file.size > limit || signal.aborted) throw new Error();
  const magic = new Uint8Array(await file.slice(0,2).arrayBuffer());
  if (signal.aborted) throw new Error();
  let stream = file.stream();
  if (magic[0] === 31 && magic[1] === 139) {
    if (typeof DecompressionStream !== 'function') throw new Error();
    stream = stream.pipeThrough(new DecompressionStream('gzip'));
  }
  const reader = stream.getReader(), decoder = new TextDecoder('utf-8', {fatal:true});
  const stop = () => { reader.cancel().catch(()=>{}); };
  signal.addEventListener('abort', stop, {once:true});
  let bytes = 0, text = '';
  try {
    for (;;) {
      if (signal.aborted) throw new Error();
      const {done,value} = await reader.read();
      if (done) break;
      bytes += value.byteLength;
      if (bytes > limit) throw new Error();
      text += decoder.decode(value,{stream:true});
    }
    text += decoder.decode();
    if (signal.aborted || !bytes || text.includes('\0') || text.includes('<!DOCTYPE')) throw new Error();
    const parsed = new DOMParser().parseFromString(text,'application/xml');
    const root = parsed.documentElement;
    if (!root || root.tagName !== 'tv' || root.namespaceURI ||
        parsed.getElementsByTagNameNS('*','parsererror').length) throw new Error();
    return root;
  } finally {
    signal.removeEventListener('abort',stop);
    await reader.cancel().catch(()=>{});
    reader.releaseLock();
  }
}
function dvbGuideDirect(element, tag) {
  return Array.from(element.children).find(child=>child.tagName===tag&&!child.namespaceURI);
}
function dvbGuideText(element, tag) {
  const child = dvbGuideDirect(element,tag);
  let text = '';
  for (const part of child?.childNodes || []) {
    if (part.nodeType === 1) break;
    if (part.nodeType === 3 || part.nodeType === 4) text += part.nodeValue;
  }
  return text.trim();
}
function dvbGuideIndex(root) {
  const channels = new Map();
  for (const child of root.children) {
    if (child.tagName !== 'channel' || child.namespaceURI) continue;
    const id = child.getAttribute('id');
    if (!dvbXmltvKey(id)) continue;
    const name = dvbGuideText(child,'display-name').slice(0,256);
    const previous = channels.get(id);
    channels.set(id,{id,name:previous?.name || name,count:(previous?.count || 0)+1});
  }
  return channels;
}
function dvbGuideEvidenceForKeys(root, index, keys, minutes=0) {
  const states = new Map(), pending = new Map();
  for (const key of keys) {
    const channel = index.get(key);
    if (!dvbXmltvKey(key)) states.set(key,'unsupported-id');
    else if (!channel) states.set(key,'missing');
    else if (channel.count !== 1) states.set(key,'ambiguous');
    else if (!channel.name) states.set(key,'incomplete');
    else pending.set(key,{found:false,invalid:false});
  }
  for (const child of root.children) {
    if (child.tagName !== 'programme' || child.namespaceURI) continue;
    const state = pending.get(child.getAttribute('channel'));
    if (!state) continue;
    state.found = true;
    const start = dvbGuideStamp(child.getAttribute('start')), end = dvbGuideStamp(child.getAttribute('stop'));
    const shifted = [start,end].map(time=>new Date(time+minutes*60000).getUTCFullYear());
    if (!(start < end) || !dvbGuideText(child,'title') ||
        shifted.some(year=>!(year>=1 && year<=9999))) state.invalid = true;
  }
  for (const [key,state] of pending)
    states.set(key,!state.found?'incomplete':state.invalid?'invalid-programme':'valid');
  return states;
}
function dvbGuideEvidence(root, index, key) {
  return dvbGuideEvidenceForKeys(root,index,[key]).get(key);
}
function dvbGuidePriorityOptions(target) {
  return target==='epgd'?[0,1,2,3]:target==='extepg'?[1,2]:[];
}
function dvbGuideManifest(text, backendId) {
  const cfg=JSON.parse(text);
  // JSON.parse alone silently accepts duplicate object member names. Match
  // the existing operator helper, including duplicate native mapping keys.
  const tokens=text.match(/"(?:\\.|[^"\\])*"|[{}\[\]:,]/g)||[], stack=[];
  for (let i=0;i<tokens.length;i++) {
    const token=tokens[i];
    if (token==='{' || token==='[') stack.push(new Set());
    else if (token==='}' || token===']') stack.pop();
    else if (token.startsWith('"') && tokens[i+1]===':') {
      const key=JSON.parse(token), keys=stack.at(-1);
      if (keys.has(key)) throw new Error();
      keys.add(key);
    }
  }
  const object = value=>value!==null && typeof value==='object' && !Array.isArray(value);
  if (!object(cfg) || Object.keys(cfg).sort().join(',')!=='backend,mapping,minutes,priorities,source,target,version' ||
      cfg.version!==1 || cfg.backend!==backendId || !/^[A-Za-z0-9._-]{1,128}$(?![\s\S])/.test(backendId) ||
      typeof cfg.source!=='string' || !/^[a-f0-9]{32}$(?![\s\S])/.test(cfg.source) ||
      !Number.isInteger(cfg.minutes) || Math.abs(cfg.minutes)>1440 ||
      !object(cfg.mapping) || !object(cfg.priorities)) throw new Error();
  const ids=Object.keys(cfg.mapping), allowed=dvbGuidePriorityOptions(cfg.target);
  if (ids.length<1 || ids.length>100 || Object.keys(cfg.priorities).length!==ids.length ||
      ids.some(id=>id.length>256 || !nativeDvbGuideId(id) || !dvbXmltvKey(cfg.mapping[id]) ||
        !Object.prototype.hasOwnProperty.call(cfg.priorities,id) || !allowed.includes(cfg.priorities[id]))) throw new Error();
  return cfg;
}
function dvbGuideCurrentInventory(result, backendId, nativeId) {
  if (result.meta?.partial !== false || result.meta.sources?.length !== 1 ||
      result.meta.sources[0].backendId !== backendId || result.meta.sources[0].state !== 'ok' ||
      !Array.isArray(result.items) || result.items.length > 50000 ||
      result.page?.hasMore !== false || result.page.nextCursor !== null ||
      result.page.limit !== Math.max(1,result.items.length) ||
      result.links?.self !== '/api/v1/channels?backendId='+backendId+'&view=catalog' ||
      result.links.next !== null) return false;
  const seen = new Set();
  for (const row of result.items) {
    if (row.backendId !== backendId || typeof row.channelId !== 'string' ||
        !/^[A-Za-z0-9._-]{1,256}$(?![\s\S])/.test(row.channelId) || seen.has(row.channelId)) return false;
    seen.add(row.channelId);
  }
  return (Array.isArray(nativeId)?nativeId:[nativeId]).every(id=>nativeDvbGuideId(id) && seen.has(id));
}
// Only an opaque operation reference/status survives a Settings rerender.
// Guide/mapping bytes and approvals belong exclusively to the mounted editor.
const dvbGuideOperations = new Map();
function appendDvbGuideSettings(parent, backendId, api, isCurrent, getNative, publicationOptions={}) {
  const node = (tag,text) => addText(document.createElement(tag),text);
  const details = document.createElement('details');
  details.className='dvb-guide-settings';
  details.appendChild(node('summary',frontendTranslate('settings.dvbGuide.title','DVB-XMLTV-Zuordnung prüfen')));
  details.appendChild(node('p',frontendTranslate('settings.dvbGuide.hint','DVB-Sender oben auswählen, eine XMLTV-Datei öffnen und den passenden Programmsender wählen. Bei der lokalen Prüfung bleibt die Datei im Browser.')));
  const file = document.createElement('input');
  file.type='file'; file.accept='.xml,.xmltv,.gz,application/xml,application/gzip';
  const fileLabel = node('label',frontendTranslate('settings.dvbGuide.file','XMLTV-Datei'));
  fileLabel.appendChild(file);
  const search = document.createElement('input');
  search.type='search'; search.maxLength=128;
  search.placeholder=frontendTranslate('settings.dvbGuide.search','XMLTV-Sender suchen');
  search.setAttribute('aria-label',search.placeholder);
  const choices = document.createElement('select');
  choices.setAttribute('aria-label',frontendTranslate('settings.dvbGuide.choice','XMLTV-Sender'));
  const checkButton = node('button',frontendTranslate('settings.dvbGuide.check','Zuordnung prüfen'));
  checkButton.type='button';
  const status = node('p','');
  status.setAttribute('role','status');
  const results = node('p','');
  results.setAttribute('role','status');
  const translationPrefix='settings.dvbGuide.';
  const tr = (key, fallback)=>frontendTranslate(translationPrefix+key,fallback);
  const draftBox=document.createElement('section');
  draftBox.appendChild(node('h4',tr('draftTitle','Zuordnungsliste')));
  draftBox.appendChild(node('p',tr('draftHint','Sender hinzufügen, EPG-System und Prioritäten wählen. Die Liste kann gespeichert, wieder geöffnet und für eine Server-Vorschau verwendet werden.')));
  const addButton=node('button',tr('addMapping','Sender zur Liste hinzufügen'));
  addButton.type='button';
  const target=document.createElement('select');
  const targetLabel=node('label',tr('target','EPG-System'));
  for (const [value,label] of [['',tr('chooseTarget','EPG-System auswählen')],['extepg','ExtEPG'],['epgd','epgd']]) {
    const option=node('option',label);option.value=value;target.appendChild(option);
  }
  targetLabel.appendChild(target);
  const minutes=document.createElement('input');
  minutes.type='number';minutes.min='-1440';minutes.max='1440';minutes.step='1';minutes.value='0';
  const minutesLabel=node('label',tr('minutes','Zeitkorrektur (Minuten)'));
  minutesLabel.appendChild(minutes);
  const list=document.createElement('ul');
  const load=document.createElement('input');
  load.type='file';load.accept='.json,application/json';
  const loadLabel=node('label',tr('loadMapping','Gespeicherte Zuordnungsliste öffnen'));
  loadLabel.appendChild(load);
  const save=node('button',tr('saveMapping','Zuordnungsliste speichern'));
  save.type='button';
  const saveCatalog=node('button',tr('saveCatalog','Senderbestand für EPG-Übergabe speichern'));
  saveCatalog.type='button';
  const clear=node('button',tr('clearMapping','Neue leere Zuordnungsliste'));
  clear.type='button';
  const draftStatus=node('p','');draftStatus.setAttribute('role','status');
  for (const element of [addButton,targetLabel,minutesLabel,list,loadLabel,save,saveCatalog,clear,draftStatus]) draftBox.appendChild(element);
  const publicationAvailable=typeof api.previewDvbGuide==='function'&&typeof api.publishDvbGuide==='function';
  const publicationBox=document.createElement('section');
  publicationBox.className='dvb-guide-publication';
  publicationBox.appendChild(node('h4',tr('publicationTitle','EPG-Übergabe')));
  publicationBox.appendChild(node('p',tr('publicationHint','Die Server-Vorschau überträgt Zuordnung und XMLTV an die Suite, verändert aber keine EPG-Dateien. Erst die bestätigte Übergabe startet einen Auftrag.')));
  const profile=document.createElement('input');profile.type='text';profile.maxLength=32;profile.autocomplete='off';
  const profileLabel=node('label',tr('profile','Vorhandenes EPG-Profil (optional)'));profileLabel.appendChild(profile);
  publicationBox.appendChild(profileLabel);
  publicationBox.appendChild(node('p',tr('profileHint','32-stellige Profil-ID des eingerichteten EPG-Systems. Leer verwendet die ID der Zuordnungsliste.')));
  const ownerFile=document.createElement('input');ownerFile.type='file';ownerFile.accept='.conf,.txt,text/plain';
  const ownerLabel=node('label',tr('ownerFile','ExtEPG: aktueller channelmap-Export'));ownerLabel.appendChild(ownerFile);
  publicationBox.appendChild(ownerLabel);
  const previewButton=node('button',tr('serverPreview','Server-Vorschau erstellen'));previewButton.type='button';
  const publishButton=node('button',tr('publish','EPG-Übergabe bestätigen'));publishButton.type='button';publishButton.disabled=true;
  const previewStatus=node('p','');previewStatus.setAttribute('role','status');
  const operationStatus=node('p','');operationStatus.setAttribute('role','status');
  const operationRefresh=node('button',tr('operationRefresh','Auftragsstatus aktualisieren'));operationRefresh.type='button';
  for(const el of [previewButton,publishButton,previewStatus,operationStatus,operationRefresh])publicationBox.appendChild(el);
  if(publicationAvailable)draftBox.appendChild(publicationBox);
  let guideFile=null, publicationPreview=null, candidate=null, operationStream=null, watchedRecord=null;
  let operationRead=null, operationReadAgain=false;
  let draft=new Map(), sourceId='', importGeneration=0, exportRead=null;
  let root = null, index = new Map(), fileRead = null, inventoryRead = null, disposed = false;
  const current = () => !disposed && isCurrent();
  const opaque=(value,n)=>typeof value==='string'&&value.length===n&&/^[0-9a-f]+$(?![\s\S])/.test(value);
  const operationActive=record=>record&&(record.submitting||['accepted','queued','dispatching','executed_unverified'].includes(record.state));
  const publicationRecord=()=>dvbGuideOperations.get(backendId);
  const randomId=()=>Array.from(crypto.getRandomValues(new Uint8Array(16)),b=>b.toString(16).padStart(2,'0')).join('');
  function publicationControls() {
    ownerLabel.hidden=target.value!=='extepg';
    const active=operationActive(publicationRecord());
    previewButton.disabled=!!publicationPreview||!!active;
    publishButton.disabled=!candidate||!!publicationPreview||!!active;
    publishButton.textContent=candidate?.retry
      ? tr('retryPublish','Gleichen Auftrag erneut senden') : tr('publish','EPG-Übergabe bestätigen');
    operationRefresh.hidden=!publicationRecord()?.id;
  }
  function invalidatePublication() {
    if(publicationPreview)publicationPreview.abort();
    publicationPreview=null;candidate=null;previewStatus.textContent='';
    publicationControls();
  }
  function closePublicationStream() {
    if(operationStream)operationStream.close();
    operationStream=null;
  }
  function displayOperation(record) {
    if(!record){operationStatus.textContent='';return;}
    const state=record.state;
    const label=record.submitting?tr('submitting','EPG-Übergabe wird beauftragt …'):
      state==='succeeded'?tr('operationDone','EPG-Übergabeauftrag ausgeführt. Eine Übernahme durch den EPG-Dienst oder den VDR ist nicht bestätigt.'):
      state==='outcome_unknown'||state==='submission_unknown'?tr('operationUnknown','Ergebnis nicht bestätigt. Nicht automatisch wiederholen; EPG-Dienst und Auftragsstatus prüfen.'):
      operationActive(record)?tr('operationRunning','EPG-Übergabe läuft …'):
      tr('operationFailed','EPG-Übergabe nicht ausgeführt. Neue Vorschau erstellen.');
    operationStatus.textContent=label+(record.id?' · '+record.id:'');
  }
  async function readPublicationOperation() {
    const record=publicationRecord();
    if(!current()||!record?.id)return;
    if(operationRead){operationReadAgain=true;return;}
    const owner=new AbortController();operationRead=owner;
    try {
      const result=await api.getOperation({operationId:record.id,cache:'no-store',signal:owner.signal});
      if(!current()||operationRead!==owner||publicationRecord()!==record)return;
      const data=result?.data;
      if(!data||data.operationId!==record.id||data.backendId!==backendId||
         !['accepted','queued','dispatching','executed_unverified','succeeded','outcome_unknown','failed_before_dispatch','failed_verified','rejected','conflict','cancelled'].includes(data.state))throw new Error();
      record.state=data.state;displayOperation(record);
      if(!operationActive(record))closePublicationStream();
      publicationControls();
    } catch (_) {
      if(current()&&operationRead===owner&&publicationRecord()===record)
        operationStatus.textContent=tr('operationReadError','Auftragsstatus derzeit nicht verfügbar. Erneut abrufen.')+' · '+record.id;
    } finally {
      if(operationRead===owner) {
        operationRead=null;
        if(operationReadAgain){operationReadAgain=false;if(current())void readPublicationOperation();}
      }
    }
  }
  function syncPublicationOperation() {
    if(!current())return;
    const record=publicationRecord();
    if(watchedRecord!==record) {
      if(watchedRecord?.listener===syncPublicationOperation)watchedRecord.listener=null;
      watchedRecord=record;
      closePublicationStream();
      if(operationRead){operationRead.abort();operationRead=null;}
      operationReadAgain=false;
    }
    if(record)record.listener=syncPublicationOperation;
    displayOperation(record);publicationControls();
    if(record?.id&&operationActive(record)&&!operationStream) {
      try {
        const stream=publicationOptions.createOperationSource?.(record.id);
        if(stream) {
          operationStream=stream;
          const active=()=>current()&&operationStream===stream&&publicationRecord()===record;
          stream.onopen=()=>{if(active())void readPublicationOperation();};
          stream.addEventListener('operation',event=>{try{
            if(active()&&JSON.parse(event.data).operationId===record.id)void readPublicationOperation();
          }catch(_){}});
          stream.addEventListener('resync',()=>{if(active())void readPublicationOperation();});
        }
      } catch (_) { /* manual refresh remains available */ }
    }
    if(record?.id)void readPublicationOperation();
  }
  function currentManifest() {
    if(!sourceId)sourceId=randomId();
    return dvbGuideManifest(JSON.stringify({version:1,backend:backendId,source:sourceId,target:target.value,
      mapping:Object.fromEntries(Array.from(draft,([id,row])=>[id,row.key])),
      minutes:minutes.value===''?null:Number(minutes.value),
      priorities:Object.fromEntries(Array.from(draft,([id,row])=>[id,row.priority]))}),backendId);
  }
  async function previewPublication() {
    if(!current()||!publicationAvailable||operationActive(publicationRecord())||publicationPreview)return;
    invalidatePublication();
    let cfg;
    try{cfg=currentManifest();}catch(_){
      previewStatus.textContent=tr('draftIncomplete','Bitte Sender hinzufügen, EPG-System, Prioritäten und gültige Zeitkorrektur wählen.');return;
    }
    if(!root||!guideFile){previewStatus.textContent=tr('selectFile','Bitte aktuelle XMLTV-Datei öffnen.');return;}
    const profileId=profile.value.trim(),owner=cfg.target==='extepg'?ownerFile.files?.[0]:null;
    if(profileId&&!opaque(profileId,32)){previewStatus.textContent=tr('profileError','Bitte eine gültige Profil-ID eingeben.');return;}
    if(cfg.target==='extepg'&&!owner){previewStatus.textContent=tr('ownerRequired','Bitte aktuellen ExtEPG-channelmap-Export öffnen.');return;}
    const payload={sourceId:cfg.source,target:cfg.target,profileId,approval:'',mapping:JSON.stringify(cfg),xmltv:guideFile,ownerExport:owner};
    const request=new AbortController();publicationPreview=request;publicationControls();
    previewStatus.textContent=tr('previewRunning','Server-Vorschau wird erstellt …');
    const active=()=>current()&&publicationPreview===request&&!request.signal.aborted;
    try{
      const data=await api.previewDvbGuide({backendId,headers:publicationOptions.mutationHeaders?.()||{},signal:request.signal},payload);
      if(!active())return;
      const labels={
        owner_pending:tr('ownerPending','epgd-Zuordnung steht noch aus.'),
        present_in_owner_file:tr('ownerPresent','epgd-Zuordnung in Owner-Datei vorhanden.'),
        complete_in_export:tr('ownerComplete','ExtEPG-Zuordnungen im Export vollständig.'),
        partial_in_export:tr('ownerPartial','ExtEPG-Zuordnungen im Export teilweise vorhanden.'),
        unmapped_in_export:tr('ownerUnmapped','ExtEPG-Zuordnung im Export fehlt.'),
        conflict:tr('ownerConflict','Konflikt mit vorhandenen ExtEPG-Zuordnungen.')
      };
      const states=cfg.target==='epgd'?['owner_pending','present_in_owner_file']:
        ['complete_in_export','partial_in_export','unmapped_in_export','conflict'];
      if(!data||data.backend!==backendId||data.source!==cfg.source||data.target!==cfg.target||
        data.mapped!==Object.keys(cfg.mapping).length||data.nativeImport!=='not_verified'||!states.includes(data.mapping)||
        (data.mapping==='conflict'?data.digest!==null:!opaque(data.digest,64)))throw new Error();
      previewStatus.textContent=tr('previewReady','Server-Vorschau geprüft. Keine Veröffentlichung und kein bestätigter Import.')+
        ' · '+tr('mappedCount','Sender: ')+data.mapped+' · '+labels[data.mapping];
      if(data.digest)candidate={payload:{...payload,approval:data.digest},key:'dvb-guide-'+randomId()};
    }catch(_){if(active())previewStatus.textContent=tr('previewError','Server-Vorschau nicht verfügbar. Zuordnung, EPG-Profil, Owner-Datei und Server prüfen.');}
    finally{if(publicationPreview===request){publicationPreview=null;publicationControls();}}
  }
  async function publishPublication() {
    if(!current()||!candidate||publicationPreview||operationActive(publicationRecord()))return;
    const approved=candidate;
    const record={id:'',state:'accepted',submitting:true,listener:null};
    dvbGuideOperations.set(backendId,record);syncPublicationOperation();
    try{
      const result=await api.publishDvbGuide({backendId,headers:publicationOptions.mutationHeaders?.()||{},idempotencyKey:approved.key},approved.payload);
      if(dvbGuideOperations.get(backendId)!==record)return;
      if(typeof result?.operationId!=='string'||!/^op_[0-9a-f]{32}$(?![\s\S])/.test(result.operationId))throw new Error();
      record.id=result.operationId;record.state='accepted';
      if(current()&&candidate===approved){candidate=null;previewStatus.textContent='';}
    }catch(_){
      if(dvbGuideOperations.get(backendId)===record)record.state='submission_unknown';
      if(current()&&candidate===approved)approved.retry=true;
      // If the same preview is still present, an explicit retry uses the
      // identical immutable payload and key. Never auto-replay.
    }finally{
      record.submitting=false;
      if(dvbGuideOperations.get(backendId)===record)record.listener?.();
    }
  }
  function invalidateNative() {
    if (inventoryRead) inventoryRead.abort();
    inventoryRead=null;
    if(exportRead){exportRead=null;draftStatus.textContent='';}
    results.textContent='';
  }
  function refreshChoices() {
    invalidateNative();
    choices.replaceChildren();
    const placeholder=node('option',frontendTranslate('settings.dvbGuide.choose','XMLTV-Sender auswählen'));
    placeholder.value='';choices.appendChild(placeholder);
    const query=search.value.trim().toLowerCase();
    let matches=0;
    for (const row of index.values()) {
      if (query && !row.name.toLowerCase().includes(query) && !row.id.toLowerCase().includes(query)) continue;
      matches++;
      if (matches>100) continue;
      const option=node('option',(row.name ? row.name+' · ' : '')+row.id);
      option.value=row.id;choices.appendChild(option);
    }
    choices.value='';
    if (root) status.textContent=matches>100
      ? frontendTranslate('settings.dvbGuide.refine','Erste 100 Treffer. Suche eingrenzen.')
      : frontendTranslate('settings.dvbGuide.matches','Gefundene XMLTV-Sender: ') + matches;
  }
  async function loadFile() {
    if (!current()) return;
    if (fileRead) fileRead.abort();
    const owner=new AbortController();fileRead=owner;
    guideFile=null;invalidatePublication();root=null;index=new Map();search.value='';refreshChoices();
    status.textContent='';
    const incoming=file.files?.[0];
    if (!incoming) return;
    status.textContent=frontendTranslate('settings.dvbGuide.loading','XMLTV-Datei wird geprüft …');
    try {
      const parsed=await readDvbGuideFile(incoming,owner.signal);
      if (!current() || fileRead!==owner || owner.signal.aborted) return;
      root=parsed;guideFile=incoming;index=dvbGuideIndex(root);refreshChoices();renderDraft();
    } catch (_) {
      if (current() && fileRead===owner && !owner.signal.aborted)
        status.textContent=frontendTranslate('settings.dvbGuide.fileError','XMLTV-Datei kann nicht gelesen werden (ungültiges Format, zu groß oder GZIP nicht unterstützt).');
    }
  }
  function changeDraft() {
    importGeneration++;
    invalidatePublication();
    invalidateNative();
    draftStatus.textContent='';
  }
  function renderDraft() {
    list.replaceChildren();
    const priorityText = target.value==='epgd'?
      [tr('merge0','0 – Ohne DVB-Merge'),tr('merge1','1 – Führend'),tr('merge2','2 – Ergänzung'),tr('merge3','3 – Ergänzung mit Bildern')]:
      ['',tr('position1','1 – Zeitraster'),tr('position2','2 – Details')];
    for (const [id,row] of draft) {
      const name=row.name || index.get(row.key)?.name || '';
      const item=node('li',(name?name+' · ':'')+id+' → '+row.key);
      const label=node('label',tr('priority','Priorität'));
      const priority=document.createElement('select');
      priority.setAttribute('aria-label',tr('priority','Priorität')+' · '+id);
      const placeholder=node('option',tr('choosePriority','Priorität auswählen'));
      placeholder.value='';priority.appendChild(placeholder);
      for (const value of dvbGuidePriorityOptions(target.value)) {
        const option=node('option',priorityText[value]);option.value=String(value);priority.appendChild(option);
      }
      priority.value=row.priority===null?'':String(row.priority);
      priority.addEventListener('change',()=>{
        changeDraft();row.priority=priority.value===''?null:Number(priority.value);
      });
      label.appendChild(priority);item.appendChild(label);
      const remove=node('button',tr('removeMapping','Zuordnung entfernen'));remove.type='button';
      remove.setAttribute('aria-label',tr('removeMapping','Zuordnung entfernen')+' · '+id);
      remove.addEventListener('click',()=>{changeDraft();draft.delete(id);renderDraft();});
      item.appendChild(remove);list.appendChild(item);
    }
  }
  function newDraft() {
    changeDraft();draft=new Map();sourceId='';target.value='';minutes.value='0';load.value='';profile.value='';ownerFile.value='';renderDraft();publicationControls();
  }
  async function importDraft() {
    if (!current() || !load.files?.[0]) return;
    changeDraft();
    const generation=importGeneration, incoming=load.files[0];
    try {
      if (incoming.size<1 || incoming.size>1024*1024) throw new Error();
      const cfg=dvbGuideManifest(new TextDecoder('utf-8',{fatal:true}).decode(await incoming.arrayBuffer()),backendId);
      if (!current() || generation!==importGeneration) return;
      invalidatePublication();
      draft=new Map(Object.entries(cfg.mapping).map(([id,key])=>[id,{key,priority:cfg.priorities[id]}]));
      sourceId=cfg.source;target.value=cfg.target;minutes.value=String(cfg.minutes);profile.value='';ownerFile.value='';renderDraft();publicationControls();
      draftStatus.textContent=tr('loadedMapping','Zuordnungsliste geöffnet. Beim Speichern werden alle Sender und XMLTV-Daten erneut geprüft.');
    } catch (_) {
      if (current() && generation===importGeneration) draftStatus.textContent=tr('mappingFileError','Ungültige Zuordnungsliste oder anderes Backend. Die bisherige Liste bleibt erhalten.');
    } finally { if (current() && generation===importGeneration) load.value=''; }
  }
  async function exportDraft(catalogOnly=false) {
    if (!current()) return;
    changeDraft();
    let cfg;
    try {
      cfg=currentManifest();
    } catch (_) {
      draftStatus.textContent=tr('draftIncomplete','Bitte Sender hinzufügen, EPG-System, Prioritäten und gültige Zeitkorrektur wählen.');return;
    }
    if (!root) { draftStatus.textContent=tr('selectFile','Bitte aktuelle XMLTV-Datei öffnen.');return; }
    const owner=new AbortController();inventoryRead=owner;exportRead=owner;
    const checkedRoot=root, checkedIndex=index;
    const active=()=>current() && inventoryRead===owner && !owner.signal.aborted && root===checkedRoot;
    draftStatus.textContent=tr('checking','Aktueller Senderbestand wird geprüft …');
    try {
      const catalog=await api.getChannels({cache:'no-store',signal:owner.signal,
        query:{backendIds:[backendId],view:'catalog'}});
      if (!active()) return;
      if (!dvbGuideCurrentInventory(catalog,backendId,Object.keys(cfg.mapping))) throw new Error();
      const evidence=dvbGuideEvidenceForKeys(checkedRoot,checkedIndex,new Set(Object.values(cfg.mapping)),cfg.minutes);
      const invalid=Object.entries(cfg.mapping).filter(([,key])=>evidence.get(key)!=='valid');
      if (invalid.length) {
        draftStatus.textContent=tr('draftInvalid','Zuordnungen nicht bestätigt: ')+invalid.map(([id,key])=>id+' → '+key).join(', ');return;
      }
      // The helper's existing catalog contract requires a complete native
      // inventory, not merely the mapped stations. Export only the fields
      // it actually consumes, never stream locators, names or metadata.
      const exported = catalogOnly ? {
        items:catalog.items.map(({backendId,channelId})=>({backendId,channelId})),
        page:{limit:catalog.page.limit,hasMore:false,nextCursor:null},
        meta:{partial:false,sources:[{backendId,state:'ok'}]},
        links:{self:catalog.links.self,next:null}
      } : cfg;
      const url=URL.createObjectURL(new Blob([JSON.stringify(exported,null,2)+'\n'],{type:'application/json'}));
      const anchor=document.createElement('a');anchor.href=url;
      anchor.download='vdr-suite-dvb-'+sourceId+(catalogOnly?'-catalog':'')+'.json';
      try { anchor.click(); } finally { setTimeout(()=>URL.revokeObjectURL(url),0); }
      draftStatus.textContent=catalogOnly
        ? tr('exportedCatalog','Senderbestand zum Speichern bereitgestellt. Für die EPG-Übergabe werden auch die Zuordnungsliste und die ursprüngliche XMLTV-Datei benötigt.')
        : tr('exportedMapping','Datei zum Speichern bereitgestellt. Kein EPG-Import.');
    } catch (_) {
      if (active()) draftStatus.textContent=catalogOnly
        ? tr('catalogExportError','Senderbestand konnte nicht gespeichert werden. Senderbestand und Browser prüfen.')
        : tr('exportError','Zuordnungsliste konnte nicht gespeichert werden. Senderbestand und Browser prüfen.');
    } finally { if(exportRead===owner)exportRead=null;if(inventoryRead===owner)inventoryRead=null; }
  }
  async function checkMapping(add=false) {
    if (!current()) return;
    invalidateNative();
    const native=getNative(), key=choices.value;
    if (!native || !nativeDvbGuideId(native.channelId)) {
      results.textContent=frontendTranslate('settings.dvbGuide.selectDvb','Bitte oben einen DVB-Sender auswählen.');return;
    }
    if (!root || !index.has(key)) {
      results.textContent=frontendTranslate('settings.dvbGuide.selectXmltv','Bitte XMLTV-Datei und Programmsender auswählen.');return;
    }
    const owner=new AbortController();inventoryRead=owner;
    const checkedRoot=root, checkedIndex=index;
    const active=()=>current() && inventoryRead===owner && !owner.signal.aborted &&
      root===checkedRoot && getNative()?.channelId===native.channelId && choices.value===key;
    results.textContent=frontendTranslate('settings.dvbGuide.checking','Aktueller Senderbestand wird geprüft …');
    try {
      const catalog=await api.getChannels({cache:'no-store',signal:owner.signal,
        query:{backendIds:[backendId],view:'catalog'}});
      if (!active()) return;
      if (!dvbGuideCurrentInventory(catalog,backendId,native.channelId)) throw new Error();
      const evidence=dvbGuideEvidence(checkedRoot,checkedIndex,key);
      if (add && evidence==='valid') {
        if (draft.size>=100 && !draft.has(native.channelId)) {
          draftStatus.textContent=tr('draftLimit','Maximal 100 Sender pro Zuordnungsliste.');return;
        }
        changeDraft();
        draft.set(native.channelId,{key,name:native.name,priority:draft.get(native.channelId)?.priority??null});
        renderDraft();
        draftStatus.textContent=tr('addedMapping','Sender zur Liste hinzugefügt.');
      }
      const messages={
        valid:frontendTranslate('settings.dvbGuide.valid','XMLTV-Zuordnung vorhanden und Programmdaten gültig. Nicht gespeichert oder veröffentlicht.'),
        ambiguous:frontendTranslate('settings.dvbGuide.ambiguous','XMLTV-ID mehrfach vorhanden. Keine eindeutige Zuordnung.'),
        incomplete:frontendTranslate('settings.dvbGuide.incomplete','XMLTV-Sender oder Programmdaten unvollständig.'),
        'invalid-programme':frontendTranslate('settings.dvbGuide.invalid','XMLTV-Programmdaten enthalten ungültige Zeiten oder Titel.')
      };
      results.textContent=native.channelId+' → '+key+' · '+(messages[evidence] ||
        frontendTranslate('settings.dvbGuide.missing','XMLTV-ID nicht vorhanden oder ungültig.'));
    } catch (_) {
      if (active()) results.textContent=frontendTranslate('settings.dvbGuide.inventoryError','Aktueller DVB-Senderbestand konnte nicht bestätigt werden. Erneut versuchen.');
    }
  }
  file.addEventListener('change',loadFile);
  search.addEventListener('input',refreshChoices);
  choices.addEventListener('change',invalidateNative);
  checkButton.addEventListener('click',()=>checkMapping());
  addButton.addEventListener('click',()=>checkMapping(true));
  target.addEventListener('change',()=>{changeDraft();profile.value='';ownerFile.value='';for(const row of draft.values())row.priority=null;renderDraft();publicationControls();if(draft.size)draftStatus.textContent=tr('prioritiesChanged','Für das gewählte EPG-System bitte Prioritäten neu auswählen.');});
  minutes.addEventListener('input',changeDraft);
  load.addEventListener('change',importDraft);
  save.addEventListener('click',()=>exportDraft());
  saveCatalog.addEventListener('click',()=>exportDraft(true));
  clear.addEventListener('click',newDraft);
  profile.addEventListener('input',invalidatePublication);
  ownerFile.addEventListener('change',invalidatePublication);
  previewButton.addEventListener('click',previewPublication);
  publishButton.addEventListener('click',publishPublication);
  operationRefresh.addEventListener('click',readPublicationOperation);
  for (const element of [fileLabel,search,choices,checkButton,status,results,draftBox]) details.appendChild(element);
  parent.appendChild(details);
  refreshChoices();
  if(publicationAvailable){publicationControls();queueMicrotask(syncPublicationOperation);}
  return {invalidateNative,dispose(){disposed=true;invalidatePublication();closePublicationStream();if(operationRead)operationRead.abort();operationRead=null;if(watchedRecord?.listener===syncPublicationOperation)watchedRecord.listener=null;guideFile=null;ownerFile.value='';profile.value='';importGeneration++;if(fileRead)fileRead.abort();invalidateNative();root=null;index.clear();draft.clear();sourceId='';file.value='';load.value='';list.replaceChildren();choices.replaceChildren();status.textContent='';draftStatus.textContent='';}};
}

function appendNativeGuideSettings(parent, backendId, api, isCurrent, openIptv, publicationOptions={}) {
  const card = document.createElement('article');
  card.className = 'module-placeholder settings-card';
  const node = (tag, text) => addText(document.createElement(tag), text);
  card.appendChild(node('h3', frontendTranslate('settings.nativeGuide.title', 'Fernsehprogramm (DVB / IPTV)')));
  card.appendChild(node('p', frontendTranslate('settings.nativeGuide.hint', 'Prüft den vorhandenen VDR-EPG-Cache. Die Herkunft (DVB, ExtEPG oder epgd) und ein erfolgreicher Import sind daraus nicht ableitbar.')));
  const controls = document.createElement('div');
  const channels = document.createElement('select');
  channels.setAttribute('aria-label', frontendTranslate('settings.nativeGuide.channel', 'Sender'));
  const status = node('p', '');
  status.setAttribute('role', 'status');
  const events = document.createElement('ul');
  let disposed = false, request = null, selected = new Map(), nextCursor = null, mapping = null;
  const current = () => !disposed && card.isConnected && isCurrent();
  function cancel() {
    if (request) request.abort();
    request = null;
  }
  function start() {
    cancel();
    const owner = new AbortController();
    request = owner;
    return owner;
  }
  const active = owner => current() && request === owner && !owner.signal.aborted;
  function button(label, fn) {
    const b = node('button', label);
    b.type = 'button';
    b.addEventListener('click', fn);
    controls.appendChild(b);
    return b;
  }
  function resetResults() {
    events.replaceChildren();
    status.textContent = '';
  }
  function describe(row) {
    const type = row.channelId.startsWith('I-') ? 'IPTV' :
      /^[SCT][A-Za-z0-9.]*-/.test(row.channelId) ? 'DVB' : '';
    return (row.channelNumber > 0 ? row.channelNumber + ' · ' : '') +
      row.name + (type ? ' (' + type + ')' : '') + ' · ' + row.channelId;
  }
  async function load(cursor) {
    if (!current()) return;
    mapping?.invalidateNative();
    const owner = start();
    resetResults();
    status.textContent = frontendTranslate('settings.nativeGuide.loading', 'Sender werden geladen …');
    try {
      const result = await api.getChannels({cache:'no-store', signal:owner.signal,
        query:{backendIds:[backendId],limit:50,sort:'backendId,channelNumber,channelId',order:'asc',cursor}});
      if (!active(owner)) return;
      if (result.meta?.partial !== false || result.meta.sources?.length !== 1 ||
          result.meta.sources[0].backendId !== backendId || result.meta.sources[0].state !== 'ok' ||
          !Array.isArray(result.items) || result.items.length > 50 ||
          typeof result.page?.hasMore !== 'boolean') throw new Error();
      const rows = new Map();
      for (const row of result.items) {
        if (row.backendId !== backendId || typeof row.channelId !== 'string' ||
            !row.channelId || typeof row.name !== 'string' || rows.has(row.channelId)) throw new Error();
        rows.set(row.channelId, row);
      }
      const next = result.page.hasMore ? result.page.nextCursor : null;
      if (result.page.hasMore && (typeof next !== 'string' || !next || next === cursor)) throw new Error();
      mapping?.invalidateNative();
      selected = rows;
      nextCursor = next;
      channels.replaceChildren();
      for (const row of selected.values()) {
        const option = node('option', describe(row));
        option.value = row.channelId;
        channels.appendChild(option);
      }
      channels.value = selected.keys().next().value || '';
      status.textContent = selected.size ? frontendTranslate('settings.nativeGuide.choose', 'Sender auswählen und Programm prüfen.') : frontendTranslate('settings.nativeGuide.emptyChannels', 'Keine Sender in dieser Liste.');
    } catch (error) {
      if (!active(owner)) return;
      // Preserve the last successful page and independent navigation.
      status.textContent = error?.httpStatus === 409
        ? frontendTranslate('settings.nativeGuide.restart', 'Senderliste geändert. Bitte erneut vom Anfang laden.')
        : frontendTranslate('settings.nativeGuide.channelsError', 'Senderliste nicht verfügbar. Erneut versuchen.');
    }
  }
  async function check() {
    const row = selected.get(channels.value);
    if (!current() || !row) return;
    const owner = start();
    resetResults();
    status.textContent = frontendTranslate('settings.nativeGuide.checking', 'Programm wird geprüft …');
    const fromTime = Math.floor(Date.now()/1000);
    try {
      const result = await api.getEpgNowNext({cache:'no-store',signal:owner.signal,
        query:{backendId,channelId:row.channelId,fromTime,limit:2}});
      if (!active(owner) || channels.value !== row.channelId) return;
      if (result.backendId !== backendId || result.channelId !== row.channelId ||
          result.meta?.partial !== false || result.page?.hasMore !== false ||
          !Array.isArray(result.items) || result.items.length > 2) throw new Error();
      const verified = result.items.map(event => {
        const start = Number(event.startTime), end = Number(event.endTime);
        if (event.channelId !== row.channelId || typeof event.title !== 'string' ||
            !event.title.trim() || !Number.isSafeInteger(start) || !Number.isSafeInteger(end) ||
            start >= end || end <= fromTime) throw new Error();
        return {start,end,title:event.title};
      }).sort((a,b) => a.start-b.start);
      const clock = time => new Date(time*1000).toLocaleString(document.documentElement.lang,
        {day:'2-digit',month:'2-digit',hour:'2-digit',minute:'2-digit'});
      for (const event of verified)
        events.appendChild(node('li', clock(event.start) + ' – ' + clock(event.end) + ' · ' + event.title));
      status.textContent = verified.length ? frontendTranslate('settings.nativeGuide.found', 'Programmdaten im VDR-Cache vorhanden.') :
        frontendTranslate('settings.nativeGuide.noEvents', 'Keine Programmdaten im VDR-Cache. Die Ursache ist damit nicht geklärt.');
    } catch (_) {
      if (active(owner)) status.textContent = frontendTranslate('settings.nativeGuide.epgError', 'EPG-Abfrage nicht verfügbar. Erneut versuchen.');
    }
  }
  button(frontendTranslate('settings.nativeGuide.load', 'Senderliste laden / Anfang'), () => load(undefined));
  button(frontendTranslate('settings.nativeGuide.next', 'Nächste Sender'), () => {
    if (nextCursor) load(nextCursor);
    else if (current()) status.textContent = frontendTranslate('settings.nativeGuide.last', 'Keine weitere Senderseite. Senderliste am Anfang laden.');
  });
  controls.appendChild(channels);
  button(frontendTranslate('settings.nativeGuide.check', 'Programm prüfen'), check);
  button(frontendTranslate('settings.nativeGuide.iptv', 'IPTV-EPG einrichten'), () => { if (current()) openIptv(); });
  channels.addEventListener('change', () => { cancel(); resetResults(); mapping?.invalidateNative(); });
  card.appendChild(controls);
  card.appendChild(status);
  card.appendChild(events);
  mapping=appendDvbGuideSettings(card,backendId,api,current,()=>selected.get(channels.value),publicationOptions);
  parent.appendChild(card);
  return {dispose(){disposed=true;cancel();mapping.dispose();resetResults();channels.replaceChildren();selected.clear();}};
}

let settingsCategory = 'general';
function renderSettingsView(data) {
  disposeNativeGuideSettings();
  disposeIptvSettings();
  const deviceAdminSettings = window.VdrSuiteDeviceAdminSettings;
  if (deviceAdminSettings && typeof deviceAdminSettings.deactivate === 'function')
    deviceAdminSettings.deactivate();
  detailDataElement.replaceChildren();
  let deviceAdminMounted = false;

  const root = document.createElement('section');
  root.className = 'settings-panel settings-workspace';
  const navigation = document.createElement('nav');
  navigation.className = 'settings-navigation';
  navigation.setAttribute('aria-label', frontendTranslate('settings.title', 'Einstellungen'));
  const body = document.createElement('div');
  body.className = 'settings-content';
  const categories = [
    ['general', frontendTranslate('settings.categoryGeneral', 'Allgemein')],
    ['backend', frontendTranslate('settings.categoryBackend', 'VDR & Backend')],
    ['accounts', frontendTranslate('settings.categoryAccounts', 'Benutzer')],
    ['devices', frontendTranslate('settings.categoryDevices', 'Geräte')],
    ['playback', frontendTranslate('settings.categoryPlayback', 'Wiedergabe')],
    ['metadata', frontendTranslate('settings.categoryMetadata', 'Metadaten')],
    ['addons', frontendTranslate('settings.categoryAddons', 'Add-ons')],
    ['system', frontendTranslate('settings.categorySystem', 'System')]
  ];
  const sections = new Map(), buttons = new Map();
  function selectCategory(id) {
    if (!sections.has(id)) return;
    settingsCategory = id;
    sections.forEach((section, key) => {
      section.hidden = key !== id;
      buttons.get(key).setAttribute('aria-current', key === id ? 'true' : 'false');
    });
    if (deviceAdminSettings) {
      // Lazy first mount; thereafter keep the same owner and unsaved draft.
      if (id === 'devices' && !deviceAdminMounted &&
          typeof deviceAdminSettings.render === 'function') {
        deviceAdminMounted = true;
        inCategory('devices', panel => { deviceAdminSettings.render(panel); });
      }
      if (deviceAdminMounted && typeof deviceAdminSettings.setVisible === 'function')
        deviceAdminSettings.setVisible(id === 'devices');
    }
  }
  categories.forEach(([id, title]) => {
    const section = document.createElement('section');
    section.className = 'settings-category';
    section.dataset.settingsCategory = id;
    section.appendChild(addText(document.createElement('h2'), title));
    sections.set(id, section);
    body.appendChild(section);
    const button = addText(document.createElement('button'), title);
    button.type = 'button';
    button.addEventListener('click', () => selectCategory(id));
    buttons.set(id, button);
    navigation.appendChild(button);
  });
  root.appendChild(navigation);
  root.appendChild(body);
  // Keep owners mounted across category switches: no repeated requests or
  // lost unsaved input caused by rebuilding a Settings section.
  function inCategory(id, mount) { return mount(sections.get(id)); }

  const intro = document.createElement('article');
  intro.className = 'module-placeholder settings-card';
  intro.appendChild(addText(
    document.createElement('h3'),
    frontendTranslate('settings.title', 'Einstellungen')
  ));
  intro.appendChild(addText(
    document.createElement('p'),
    frontendTranslate(
      'settings.description',
      'Zentrale Oberfläche für Frontend-Einstellungen, Backend-Auswahl und technische Backend-Informationen.'
    )
  ));
  sections.get('general').appendChild(intro);

  inCategory('general', panel => { appendSettingsLanguageCard(panel); });

  inCategory('system', panel => { appendSettingsBuildIdentityCard(panel); });

  const addonsSettings = window.VdrSuiteAddonSettings;
  if (addonsSettings && typeof addonsSettings.render === 'function') {
    inCategory('addons', panel => {
      addonsSettings.render(panel, selectedBackendId);
      if (typeof addonsSettings.renderImageGallery === 'function') addonsSettings.renderImageGallery(panel, selectedBackendId);
      if (typeof addonsSettings.renderMusic === 'function') addonsSettings.renderMusic(panel, selectedBackendId);
      if (typeof addonsSettings.renderWeather === 'function') addonsSettings.renderWeather(panel, selectedBackendId);
      if (typeof addonsSettings.renderIptv === 'function') iptvSettings=addonsSettings.renderIptv(panel,selectedBackendId,iptvSetupBackend===selectedBackendId);
      iptvSetupBackend='';
    });
  }

  const accountAdminSettings = window.VdrSuiteAccountAdminSettings;
  if (accountAdminSettings && typeof accountAdminSettings.render === 'function') {
    inCategory('accounts', panel => { accountAdminSettings.render(panel); });
  }

  const remoteCard = document.createElement('article');
  remoteCard.className = 'module-placeholder settings-card settings-remote-card';
  remoteCard.appendChild(addText(
    document.createElement('h3'),
    frontendTranslate('settings.remoteControl', 'Fernbedienung')
  ));
  remoteCard.appendChild(addText(
    document.createElement('p'),
    frontendTranslate(
      'settings.remoteHelpDescription',
      'Tastenbelegung, Bedienung und derzeit noch nicht belegte Tasten der Web-Fernbedienung.'
    )
  ));

  const remoteHelpButton = document.createElement('button');
  remoteHelpButton.type = 'button';
  remoteHelpButton.className = 'settings-remote-help';
  remoteHelpButton.textContent = frontendTranslate(
    'settings.remoteHelpOpen',
    'Hilfe und Tastenbelegung öffnen'
  );

  const remoteHelpStatus = document.createElement('p');
  remoteHelpStatus.className = 'settings-language-status';
  remoteHelpStatus.setAttribute('role', 'status');
  remoteHelpStatus.setAttribute('aria-live', 'polite');

  remoteHelpButton.addEventListener('click', () => {
    const remote = window.VdrSuiteRemote;
    if (!remote || typeof remote.openHelp !== 'function') {
      remoteHelpStatus.textContent = frontendTranslate(
        'settings.remoteHelpUnavailable',
        'Die Fernbedienungshilfe ist derzeit nicht verfügbar.'
      );
      return;
    }

    remoteHelpStatus.textContent = '';
    remote.openHelp(false);
  });

  remoteCard.appendChild(remoteHelpButton);
  remoteCard.appendChild(remoteHelpStatus);
  sections.get('playback').appendChild(remoteCard);

  const backend = selectedBackend || {};
  const selector = backend.frontendSelector || backend;
  const backendId = selectedEpgBackendId();

  const backendCard = document.createElement('article');
  backendCard.className = 'module-placeholder settings-card';
  backendCard.appendChild(addText(
    document.createElement('h3'),
    frontendTranslate('settings.backendInfo', 'Backendinfo')
  ));

  appendSettingsLine(backendCard, frontendTranslate('settings.name', 'Name'), selector.label || backend.backendName || backendId);
  appendSettingsLine(backendCard, frontendTranslate('settings.backendId', 'Backend-ID'), backendId);
  appendSettingsLine(backendCard, frontendTranslate('settings.online', 'Online'), settingsBoolean(Boolean(backend.online)));
  appendSettingsLine(backendCard, frontendTranslate('settings.access', 'Zugriff'), selector.accessMode || backend.accessMode || '-');
  appendSettingsLine(backendCard, frontendTranslate('settings.write', 'Schreiben'), settingsBoolean(Boolean(selector.canWrite)));
  appendSettingsLine(backendCard, frontendTranslate('settings.recordings', 'Aufnahmen'), settingsBoolean(Boolean(selector.canWriteRecordings)));
  appendSettingsLine(backendCard, frontendTranslate('settings.timers', 'Timer'), settingsBoolean(Boolean(selector.canWriteTimers)));
  appendSettingsLine(backendCard, frontendTranslate('settings.searchTimers', 'Suchtimer'), settingsBoolean(Boolean(selector.canWriteSearchTimers)));

  sections.get('backend').appendChild(backendCard);
  const guideApiFactory = window.VdrSuitePublicV1Client;
  if (guideApiFactory && backendId) {
    let api;
    try {
      api = guideApiFactory.createClient({baseUrl:window.location.origin+
        (window.VdrSuitePublicUrl?window.VdrSuitePublicUrl.basePath:''),credentials:'same-origin'});
    } catch (_) { /* Keep independent settings usable. */ }
    if (api) nativeGuideSettings = appendNativeGuideSettings(sections.get('backend'), backendId, api,
      () => browserSessionFrontendActive && selectedModule === 'settings' && selectedEpgBackendId() === backendId,
      () => selectCategory('addons'),{
        mutationHeaders:()=>window.VdrSuiteBrowserSession?.csrfHeaders?.()||{},
        createOperationSource:id=>window.VdrSuiteClientApi?.createClientOperationUpdateSource?.(id)
      });
  }

  const runtimeCard = document.createElement('article');
  runtimeCard.className = 'module-placeholder settings-card';
  runtimeCard.appendChild(addText(
    document.createElement('h3'),
    frontendTranslate('settings.frontend', 'Frontend')
  ));

  appendSettingsLine(
    runtimeCard,
    frontendTranslate('settings.activeModule', 'Aktives Modul'),
    moduleLabels[selectedModule] || selectedModule
  );
  appendSettingsLine(
    runtimeCard,
    frontendTranslate('settings.epgView', 'EPG-Ansicht'),
    epgTimeAxisMode === 'vertical'
      ? frontendTranslate('settings.epgVertical', 'Zeit vertikal')
      : frontendTranslate('settings.epgHorizontal', 'Zeit horizontal')
  );
  appendSettingsLine(runtimeCard, frontendTranslate('settings.channelOffset', 'EPG-Kanaloffset'), epgChannelOffset);
  appendSettingsLine(
    runtimeCard,
    frontendTranslate('settings.timeWindow', 'EPG-Zeitfenster'),
    epgTimeWindowPageOffset === 0
      ? frontendTranslate('settings.current24Hours', 'aktuelle 24h')
      : frontendTranslate('settings.next24Hours', 'nächste 24h')
  );

  appendSettingsLine(
    runtimeCard,
    frontendTranslate('settings.snapshotSequence', 'Snapshot-Sequenz'),
    data ? firstValue(data, ['sequence', 'snapshotSequence', 'snapshotId'], '-') : '…'
  ).id = 'settings-snapshot-sequence';
  appendSettingsLine(
    runtimeCard,
    frontendTranslate('settings.liveStatus', 'Live-Status'),
    data ? firstValue(data, ['liveStatus', 'status'], '-') : '…'
  ).id = 'settings-snapshot-live-status';

  sections.get('system').appendChild(runtimeCard);
  detailDataElement.appendChild(root);
  selectCategory(sections.has(settingsCategory) ? settingsCategory : 'general');
}


// A compact shortcut to the already-owned HEVC operation. This is a
// same-browser convenience, not a second job store or an execution path.
// The state and permissions always come from actor-owned Core GET/SSE.
let homeHevcStream = null;
let homeHevcOperationId = '';
let homeHevcReadSequence = 0;
function closeHomeHevcStream() {
  if (homeHevcStream && typeof homeHevcStream.close === 'function')
    homeHevcStream.close();
  homeHevcStream = null;
  homeHevcOperationId = '';
  ++homeHevcReadSequence;
}
function renderHevcHomeActivity() {
  const host = document.querySelector('[data-home-zone="additional-sections"]');
  if (!host) return;
  const backendId = selectedBackendId || 'default';
  const currentKey = 'vdr-suite-hevc-current-v1.' + backendId;
  let item = null;
  try {
    item = JSON.parse(window.sessionStorage.getItem(currentKey));
  } catch (_) {}
  const validItem = function (value) {
    return value && value.backendId === backendId &&
      /^rec_[0-9a-f]{32}$/.test(value.recordingId || '') &&
      /^op_[0-9a-f]{32}$/.test(value.operationId || '') &&
      value.recording && typeof value.recording === 'object';
  };
  if (!validItem(item)) {
    // Migrate the pre-Home session format: existing HEVC operations must
    // appear without navigating through folders merely to save a shortcut.
    try {
      const session = window.sessionStorage;
      const prefix = 'vdr-suite-hevc-v1.' + backendId + '.';
      for (let i = session.length - 1; i >= 0; --i) {
        const key = session.key(i) || '';
        if (!key.startsWith(prefix) || !key.endsWith('.stage')) continue;
        const rec = key.slice(prefix.length, -'.stage'.length);
        if (!/^rec_[0-9a-f]{32}$/.test(rec)) continue;
        const saved = JSON.parse(session.getItem(key));
        if (!saved || !/^op_[0-9a-f]{32}$/.test(saved.operationId || ''))
          continue;
        item = {backendId: backendId, recordingId: rec,
          operationId: saved.operationId,
          recording: {recordingId: rec, title: 'Früherer HEVC-Auftrag'}};
        session.setItem(currentKey, JSON.stringify(item));
        break;
      }
    } catch (_) {}
  }
  const valid = validItem(item);
  let section = host.querySelector('[data-home-hevc-activity]');
  if (!valid) {
    if (section) section.remove();
    closeHomeHevcStream();
    return;
  }
  if (!section) {
    section = document.createElement('section');
    section.setAttribute('data-home-hevc-activity', '');
    section.setAttribute('aria-label', 'HEVC-Aktivität');
    section.style.cssText = 'display:grid;gap:.6rem;padding:1rem;border:1px solid rgba(125,211,252,.38);border-radius:1rem;background:rgba(15,23,42,.8);color:#f8fafc';
    const heading = document.createElement('strong');
    heading.textContent = 'HEVC · Aktuelle Aktivität';
    section.appendChild(heading);
    const name = document.createElement('div');
    name.setAttribute('data-home-hevc-title', '');
    section.appendChild(name);
    const state = document.createElement('div');
    state.setAttribute('data-home-hevc-state', '');
    state.setAttribute('role', 'status');
    state.style.cssText = 'font-size:.9rem;color:#cbd5e1;overflow-wrap:anywhere';
    section.appendChild(state);
    const button = document.createElement('button');
    button.type = 'button';
    button.textContent = 'HEVC-Auftrag direkt öffnen';
    button.style.cssText = 'min-height:2.8rem;padding:.7rem 1rem;border:1px solid #7dd3fc;border-radius:.7rem;background:#102b4c;color:#fff;text-align:center;font:inherit;cursor:pointer';
    section.appendChild(button);
    host.prepend(section);
  }
  section.querySelector('[data-home-hevc-title]').textContent =
    String(item.recording.title || 'Aufnahme');
  const button = section.querySelector('button');
  button.onclick = function () {
    button.disabled = true;
    const ready = window.VdrSuiteRecordings2 &&
      typeof window.VdrSuiteRecordings2.openRecording === 'function'
      ? Promise.resolve(true)
      : (function () {
          const loader = window.VdrSuiteDeferredFrontendRuntimes;
          return loader && typeof loader.loadRecordings2 === 'function'
            ? Promise.resolve(loader.loadRecordings2()).then(function () {
                return Boolean(window.VdrSuiteRecordings2 &&
                  typeof window.VdrSuiteRecordings2.openRecording === 'function');
              })
            : Promise.resolve(false);
        }());
    ready.then(function (ok) {
      if (!ok) throw new Error('Aufnahmenansicht nicht verfügbar.');
      closeHomeHevcStream();
      selectModule('recordings2');
      window.VdrSuiteRecordings2.openRecording(
        Object.assign({}, item.recording, {
          backendId: backendId, recordingId: item.recordingId,
          id: item.recordingId, __vdrSuiteOpenHevcShrink: true
        }), {
          backendId: backendId,
          backLabel: '← Zurück zu Home',
          onClose: function () { selectModule('overview'); }
        });
    }).catch(function () {
      const state = section.querySelector('[data-home-hevc-state]');
      if (state) state.textContent =
        'Aufnahmenansicht konnte nicht geöffnet werden.';
    }).then(function () { button.disabled = false; });
  };
  const stateNode = section.querySelector('[data-home-hevc-state]');
  if (homeHevcOperationId === item.operationId && homeHevcStream) return;
  closeHomeHevcStream();
  homeHevcOperationId = item.operationId;
  stateNode.textContent = 'Aktueller Auftragsstatus wird geladen …';
  const operationId = item.operationId;
  const publicFactory = window.VdrSuitePublicV1Client;
  const api = publicFactory && typeof publicFactory.createClient === 'function'
    ? publicFactory.createClient() : null;
  const readStatus = function () {
    if (!api || typeof api.getMediaShrinkOperation !== 'function') {
      stateNode.textContent = 'Auftragsstatus derzeit nicht verfügbar.';
      return;
    }
    const sequence = ++homeHevcReadSequence;
    api.getMediaShrinkOperation({
      backendId: backendId, operationId: operationId,
      credentials: 'same-origin', cache: 'no-store'
    }).then(function (op) {
      if (sequence !== homeHevcReadSequence ||
          homeHevcOperationId !== operationId ||
          !op || op.operationId !== operationId || op.backendId !== backendId)
        return;
      if (op.state === 'succeeded' && op.resultReconciled === true)
        stateNode.textContent = 'HEVC-Kandidat geprüft und fertig – zur Veröffentlichung bereit.';
      else if (op.state === 'outcome_unknown')
        stateNode.textContent = op.recoveryClosed === true
          ? 'HEVC-Wiederherstellung beendet; ursprünglicher Ausgang ungeklärt.'
          : 'Ergebnis noch ungeklärt. Der Core prüft den vorhandenen Kandidaten.';
      else if (op.state === 'failed_verified')
        stateNode.textContent = 'Konvertierung fehlgeschlagen; kein bestätigter Kandidat.';
      else if (op.state === 'dispatching')
        stateNode.textContent = 'HEVC-Auftrag läuft im Hintergrund.';
      else
        stateNode.textContent = 'HEVC-Auftrag: ' + String(op.state || 'unbekannt');
    }).catch(function () {
      if (sequence === homeHevcReadSequence &&
          homeHevcOperationId === operationId)
        stateNode.textContent = 'Status momentan nicht erreichbar – bisherige Aufnahme bleibt erhalten.';
    });
  };
  // One read on opening and on SSE reconnect; never cyclic polling.
  readStatus();
  const live = window.VdrSuiteClientApi;
  const source = live &&
    typeof live.createClientOperationUpdateSource === 'function'
    ? live.createClientOperationUpdateSource(operationId) : null;
  if (source) {
    homeHevcStream = source;
    source.onopen = readStatus;
    source.addEventListener('operation', function (event) {
      let hint = null;
      try { hint = JSON.parse(event.data); } catch (_) {}
      if (homeHevcStream === source && hint &&
          hint.operationId === operationId) readStatus();
    });
    source.addEventListener('resync', function () {
      if (homeHevcStream === source) readStatus();
    });
  }
}
document.addEventListener('vdr-suite:hevc-activity-changed', function () {
  if (selectedModule === 'overview') renderHevcHomeActivity();
});

async function iptvProgrammeDetail(event,channel,backend,valid) {
  const active=()=>valid()&&selectedModule==='iptv'&&browserSessionFrontendActive&&
    selectedEpgBackendId()===backend&&iptvBackend===backend;
  if(!active()||event.channelId!==channel.channelId)return null;
  const loader=window.VdrSuiteDeferredFrontendRuntimes;
  if(loader&&typeof loader.loadEpgDetail==='function')await loader.loadEpgDetail();
  if(!active())return null;
  const detail=createEpgEventDetailCard(event,channel);
  detail.iptvProgrammeCurrent=()=>active()&&Number(event.endTime)>Date.now()/1000;
  if(!event.eventId){
    const create=detail.querySelector('[data-epg-create-timer-action="true"]');
    if(create)create.remove();
    detail.appendChild(addText(document.createElement('p'),'Direkter Timer nicht verfügbar. Die VDR-Ereignis-ID fehlt.'));
  }
  detail.addEventListener('click',click=>{
    if(!active()||Number(event.endTime)<=Date.now()/1000){
      click.preventDefault();
      click.stopImmediatePropagation();
      showEpgTimerStatus(detail,false,'Programm aktualisieren','Die Auswahl ist nicht mehr aktuell.');
    }
  },true);
  return detail;
}

function renderSelectedModule(data) {
  if(selectedModule==='iptv'||selectedModule==='online-videothek'){
    if(!iptvMount&&iptvBackend===selectedBackendId&&window.VdrSuiteIptv&&iptvClient)
      iptvMount=window.VdrSuiteIptv.mount(detailDataElement,{api:iptvClient,backendId:iptvBackend,
        section:selectedModule==='online-videothek'?'vod':'live',
        initialFavorite:selectedModule==='iptv'?iptvTab.initialFavorite:null,
        programmeDetail:iptvProgrammeDetail,
        mutationHeaders:()=>{const session=window.VdrSuiteBrowserSession;
          return session&&typeof session.csrfHeaders==='function'?session.csrfHeaders():{};},
        openModule:name=>{
          if(selectedModule==='iptv'&&['timers','searchtimers','recordings2'].includes(name)){
            const tab=document.querySelector('.module-tab[data-module="'+name+'"]');
            if(tab&&!tab.hidden&&!tab.disabled)tab.click();
          }
        },
        createSource:window.VdrSuiteIptv.catalogEvents,onRevoked:()=>refreshIptvVisibility(selectedBackendId)});
    if(iptvTab)iptvTab.initialFavorite=null;
    return;
  }
  if(selectedModule==='weather') {renderWeather();return;}
  if(selectedModule==='music') {
    if(!musicMount&&musicBackend===selectedBackendId&&window.VdrSuiteMusic&&musicClient) {
      const options=musicViewOptions();
      const owner=ensureMusicBrowserOwner(options);
      if(owner)owner.setExpanded(true);
      musicMount=window.VdrSuiteMusic.mount(detailDataElement,{...options,browserOwner:owner});
    }
    return;
  }
  if (selectedModule === 'image-gallery') {
    if (!imageGalleryMount && imageGalleryBackend===selectedBackendId && window.VdrSuiteImageGallery) {
      detailDataElement.replaceChildren();
      const gallery=window.VdrSuiteImageGallery;
      imageGalleryMount=gallery.mount(detailDataElement,gallery.adapterFor(selectedBackendId),{
        locale:document.documentElement.lang, initialPhoto:imageGalleryInitialPhoto
      });
      imageGalleryInitialPhoto=null;
    }
    return;
  }
  if (selectedModule === 'overview') {
    renderSnapshotMetrics(data);
    renderHevcHomeActivity();
    renderMediaToolsHomeShortcut();
    renderIptvHome();
    renderMusicHome();
    renderImageGalleryHome();
    renderWeather();
    return;
  }

  if (selectedModule === 'channels') {
    loadChannels();
    return;
  }

  if (selectedModule === 'channels2') {
    const channels2 = window.VdrSuiteChannels2;

    if (channels2 && typeof channels2.activate === 'function') {
      channels2.activate();
      return;
    }

    const deferredRuntimes = window.VdrSuiteDeferredFrontendRuntimes;

    detailDataElement.replaceChildren();

    const message = addText(
      document.createElement('p'),
      'Channels 2 wird geladen …'
    );

    message.className = 'status';
    detailDataElement.appendChild(message);

    if (
      !deferredRuntimes ||
      typeof deferredRuntimes.ensureChannels2 !== 'function'
    ) {
      message.className = 'status error';
      message.textContent =
        'Channels 2 konnte nicht geladen werden: Deferred Runtime Loader ist nicht verfügbar.';
      return;
    }

    deferredRuntimes.ensureChannels2()
      .then(function (runtime) {
        if (selectedModule !== 'channels2') {
          return;
        }

        if (!runtime || typeof runtime.activate !== 'function') {
          throw new Error('Runtime API ist nicht verfügbar.');
        }

        runtime.activate();
      })
      .catch(function (error) {
        if (selectedModule !== 'channels2') {
          return;
        }

        message.className = 'status error';
        message.textContent =
          'Channels 2 konnte nicht geladen werden: ' +
          String(error && error.message ? error.message : error);
      });

    return;
  }

  if (selectedModule === 'channelsort') {
    loadChannelSorter();
    return;
  }

  if (selectedModule === 'epg') {
    renderEpgTimelinePlaceholder(data);
    return;
  }

  if (selectedModule === 'timers') {
    loadTimers();
    return;
  }

  if (selectedModule === 'searchtimers') {
    loadSearchTimers();
    return;
  }

  if (selectedModule === 'media-import') {
    const moduleApi = mediaImportModule();
    if (moduleApi && typeof moduleApi.activate === 'function') {
      moduleApi.activate(selectedEpgBackendId(), detailDataElement);
    }
    return;
  }

  if (selectedModule === 'settings') {
    renderSettingsView(data);
    return;
  }

  renderModulePlaceholder(selectedModule, data);
}

function publishHomeResume(previousModule) {
  if (typeof document.dispatchEvent !== 'function' ||
      typeof window.CustomEvent !== 'function') return false;
  const backendId = selectedBackendId || 'default';
  document.dispatchEvent(new window.CustomEvent('vdr-suite:home-resume', {
    detail: {
      previousModule: previousModule || '',
      backendId: backendId
    }
  }));
  homeResumeBackendId = backendId;
  return true;
}

function shouldPublishHomeResume(previousModule) {
  const backendId = selectedBackendId || 'default';
  return previousModule !== 'overview' || homeResumeBackendId !== backendId;
}

function selectModule(moduleName) {
  placeMediaImportTab();
  placeImageGalleryTab();
  if (moduleName === 'media-import' &&
      (!mediaImportTab || mediaImportTab.hidden || mediaImportTab.disabled)) return;
  if (moduleName === 'image-gallery' && (!imageGalleryTab || imageGalleryTab.hidden || imageGalleryTab.disabled)) return;
  if(moduleName==='music'&&(!musicTab||musicTab.hidden||musicTab.disabled)) return;
  if(moduleName==='iptv'&&(!iptvTab||iptvTab.hidden||iptvTab.disabled))return;
  if(moduleName==='online-videothek'&&(!onlineVodTab||onlineVodTab.hidden||onlineVodTab.disabled))return;
  if(moduleName==='weather'&&(!weatherOwner||!weatherEnabled))return;
  const previousModule = selectedModule;
  // Home's capture-phase navigation and programmatic returns do not reach
  // the old Recording tab click listeners. Release the shared mount here,
  // before Home metrics or any other module take ownership.
  if (previousModule === 'recordings2' && moduleName !== 'recordings2') {
    const recordings = window.VdrSuiteRecordings2;
    if (recordings && typeof recordings.deactivate === 'function')
      recordings.deactivate();
  }
  if ((previousModule === 'iptv' || previousModule === 'online-videothek') && moduleName !== previousModule) disposeIptv();
  if (previousModule === 'settings' && moduleName !== 'settings') {
    disposeNativeGuideSettings();
    disposeIptvSettings();
    const deviceAdminSettings = window.VdrSuiteDeviceAdminSettings;
    if (deviceAdminSettings && typeof deviceAdminSettings.deactivate === 'function')
      deviceAdminSettings.deactivate();
  }
  if (previousModule === 'image-gallery' && moduleName !== 'image-gallery') disposeImageGallery();
  if(previousModule==='music'&&moduleName!=='music') disposeMusic();
  if (previousModule === 'media-import') {
    const moduleApi = mediaImportModule();
    if (moduleApi && typeof moduleApi.deactivate === 'function') moduleApi.deactivate();
  }
  const channels2 = window.VdrSuiteChannels2;

  if (
    moduleName !== 'channels2' &&
    channels2 &&
    typeof channels2.deactivate === 'function'
  ) {
    channels2.deactivate();
  }

  selectedModule = moduleName;
  if(previousModule==='overview'&&moduleName!=='overview'&&typeof renderIptvHome==='function')renderIptvHome();
  if(weatherOwner)weatherOwner.setView(false,null);
  if (moduleName !== 'overview') { closeHomeHevcStream(); clearMusicHome(); clearImageGalleryHome(); }
  renderMediaToolsHomeShortcut();

  if (moduleName === 'channels') {
    if (typeof selectedChannelId !== 'undefined') {
      selectedChannelId = '';
    }
    if (typeof selectedChannel !== 'undefined') {
      selectedChannel = null;
    }
    if (typeof selectedChannelNumber !== 'undefined') {
      selectedChannelNumber = null;
    }
    if (typeof selectedChannelDetail !== 'undefined') {
      selectedChannelDetail = null;
    }
  }

  document.querySelectorAll('.module-tab').forEach(button => {
    button.classList.toggle('active', button.dataset.module === moduleName);
  });

  if (moduleName === 'channels2') {
    renderSelectedModule(currentSnapshot || {});
    return;
  }

  // Backend selection already comes from the authenticated backend collection.
  // Independent module owners perform their own authorized reads.
  if (currentSnapshot || (browserSessionFrontendActive && selectedBackend)) {
    renderSelectedModule(currentSnapshot);
  }

  if (moduleName === 'overview' && shouldPublishHomeResume(previousModule)) {
    publishHomeResume(previousModule);
  }
}

function markSelected(backendId) {
  if (window.VdrSuiteHomeCache) window.VdrSuiteHomeCache.selectBackend(backendId);
  selectedBackendId = backendId;
  document.querySelectorAll('.backend-card').forEach(card => {
    card.classList.toggle('selected', card.dataset.backendId === backendId);
  });
}

function reportConnectionUnavailable() {
  const connection = window.VdrSuiteConnection;
  if (connection && typeof connection.unavailable === 'function') connection.unavailable();
}

// First authenticated startup landmarks, relative to document navigation.
function markHomeStartup(stage) {
  try {
    const perf = window.performance;
    const name = 'vdr-suite:startup:' + stage;
    if (perf && typeof perf.mark === 'function' &&
        typeof perf.getEntriesByName === 'function' && !perf.getEntriesByName(name).length)
      perf.mark(name);
  } catch (_) { /* optional measurement must not block the UI */ }
}

function loadBackendDetails(backend) {
  disposeNativeGuideSettings();
  const sequence = ++backendDetailSequence;
  resetMediaImportVisibility(false);
  resetImageGalleryVisibility();
  resetMusicVisibility();
  resetIptvVisibility();
  resetWeatherVisibility();
  selectedBackend = backend;
  const selector = backend.frontendSelector || backend;
  const backendId = selector.id || backend.backendId || 'default';
  currentSnapshot = null;
  markSelected(backendId);
  markHomeStartup('backend-selected');
  detailMetaElement.className = 'detail-meta';
  detailMetaElement.textContent = 'Lade Details für ' + (selector.label || backend.backendName || backendId) + '...';
  const clientApi = frontendPlatformClientApi();

  function openHome() {
    selectModule('overview');
    refreshDetailButton.disabled = false;
    markHomeStartup('home-navigation-ready');
    refreshMediaImportVisibility(backendId);
    refreshImageGalleryVisibility(backendId);
    refreshMusicVisibility(backendId);
    refreshIptvVisibility(backendId);
    refreshWeatherVisibility(backendId);
  }

  if (!clientApi || typeof clientApi.fetchClientBackendSnapshot !== 'function') {
    openHome();
    detailMetaElement.className = 'detail-meta error';
    detailMetaElement.textContent = 'Details konnten nicht geladen werden: Client API wrapper is not available';
    return;
  }

  const current = () => sequence === backendDetailSequence &&
    browserSessionFrontendActive && selectedBackend === backend && selectedBackendId === backendId;
  let rendered = false;
  function renderReady(data) {
    if (!current()) return;
    markHomeStartup('snapshot-ready');
    currentSnapshot = data;
    detailMetaElement.textContent = 'Details für ' + (selector.label || backend.backendName || backendId);
    rendered = true;
    if (selectedModule === 'settings') {
      const sequenceValue = document.getElementById('settings-snapshot-sequence');
      const liveValue = document.getElementById('settings-snapshot-live-status');
      if (sequenceValue) sequenceValue.textContent = String(firstValue(data, ['sequence', 'snapshotSequence', 'snapshotId'], '-'));
      if (liveValue) liveValue.textContent = String(firstValue(data, ['liveStatus', 'status'], '-'));
    }
    if (selectedModule === 'overview') {
      // Only the snapshot metrics need updating, not the independently mounted Home.
      renderSnapshotMetrics(data);
      markHomeStartup('home-controls-ready');
      // Two frames give a paint opportunity, not a compositor timestamp.
      if (typeof window.requestAnimationFrame === 'function')
        window.requestAnimationFrame(() => window.requestAnimationFrame(() => {
          if (current() && selectedModule === 'overview' &&
              document.visibilityState !== 'hidden' &&
              detailDataElement.getClientRects && detailDataElement.getClientRects().length)
            markHomeStartup('home-frame');
        }));
    }
  }
  // Dispatch the small snapshot before Home-resume listeners launch discovery reads.
  markHomeStartup('snapshot-requested');
  const request = clientApi.fetchClientBackendSnapshot(backendId, {
    cache: 'no-store'
  }, snapshot => {
    // The lightweight snapshot's provisional total is not the inventory.
    if (snapshot && typeof snapshot === 'object')
      renderReady(Object.assign({}, snapshot, {recordingCountPending: true}));
  });
  openHome();
  return request
    .then(data => {
      if (!current()) return;
      if (!rendered) renderReady(data);
      else {
        currentSnapshot = data;
        const metric = selectedModule === 'overview' && document.getElementById('home-recording-count');
        if (metric && metric.firstElementChild)
          metric.firstElementChild.textContent = data.recordingCountUnavailable
            ? '–' : String(valueOrZero(data.recordingCount));
      }
      markHomeStartup('recording-count-settled');
    })
    .catch(error => {
      if (!current()) return;
      if (error && error.name === 'TypeError') reportConnectionUnavailable();
      currentSnapshot = null;
      detailMetaElement.className = 'detail-meta error';
      detailMetaElement.textContent = 'Details konnten nicht geladen werden: ' + error.message;
      // Do not wipe the active module on an unrelated snapshot failure.
      refreshDetailButton.disabled = false;
    });
}

function renderBackend(backend) {
  const selector = backend.frontendSelector || backend;
  const backendId = selector.id || backend.backendId || 'default';
  const card = document.createElement('article');
  card.className = 'backend-card';
  card.dataset.backendId = backendId;
  card.tabIndex = 0;
  card.setAttribute('role', 'button');
  card.setAttribute('aria-label', 'Backend ' + (selector.label || backend.backendName || backendId) + ' auswählen');

  const header = document.createElement('div');
  header.className = 'backend-header';

  const titleBlock = document.createElement('div');
  const title = addText(document.createElement('div'), selector.label || backend.backendName || backendId || 'Unbekanntes Backend');
  title.className = 'backend-title';
  const subtitle = addText(
    document.createElement('div'),
    'ID: ' + backendId + ' · Zugriff: ' + (selector.accessMode || backend.accessMode || '-')
  );
  subtitle.className = 'backend-subtitle';
  titleBlock.appendChild(title);
  titleBlock.appendChild(subtitle);

  const status = addText(document.createElement('div'), backend.online ? 'online' : 'offline');
  status.className = 'status-pill' + (backend.online ? '' : ' offline');

  header.appendChild(titleBlock);
  header.appendChild(status);
  card.appendChild(header);

  const badges = document.createElement('div');
  badges.className = 'badge-row';
  badges.appendChild(createBadge('Schreiben', Boolean(selector.canWrite)));
  badges.appendChild(createBadge('Aufnahmen', Boolean(selector.canWriteRecordings)));
  badges.appendChild(createBadge('Timer', Boolean(selector.canWriteTimers)));
  badges.appendChild(createBadge('Suchtimer', Boolean(selector.canWriteSearchTimers)));
  card.appendChild(badges);

  card.addEventListener('click', () => loadBackendDetails(backend));
  card.addEventListener('keydown', event => {
    if (event.key === 'Enter' || event.key === ' ') {
      event.preventDefault();
      loadBackendDetails(backend);
    }
  });

  return card;
}

document.querySelectorAll('.module-tab').forEach(button => {
  button.addEventListener('click', () => {
    const moduleName = button.dataset.module;
    if (moduleName === 'overview' && selectedModule === 'overview') {
      if (typeof window.scrollTo === 'function') {
        window.scrollTo({ top: 0, left: 0, behavior: 'auto' });
      }
      return;
    }

    selectModule(moduleName);

    if (moduleName === 'overview' && typeof window.scrollTo === 'function') {
      window.scrollTo({ top: 0, left: 0, behavior: 'auto' });
    }
  });
});

document.querySelectorAll('[data-brand-module]').forEach(button => {
  // The global search dialog owns this launcher; it is not a shell module.
  if (button.dataset.brandModule === 'search') return;
  const openModule = () => {
    const moduleName = button.dataset.brandModule;
    if (!moduleName) {
      return;
    }

    if (!(moduleName === 'overview' && selectedModule === 'overview')) {
      selectModule(moduleName);
    }

    if (moduleName === 'overview') {
      if (typeof window.scrollTo === 'function') {
        window.scrollTo({ top: 0, left: 0, behavior: 'auto' });
      }
      return;
    }

    if (detailDataElement && typeof detailDataElement.scrollIntoView === 'function') {
      detailDataElement.scrollIntoView({ behavior: 'smooth', block: 'start' });
    }
  };

  button.addEventListener('click', openModule);
  button.addEventListener('keydown', event => {
    if (event.key === 'Enter' || event.key === ' ') {
      event.preventDefault();
      openModule();
    }
  });
});

refreshDetailButton.addEventListener('click', () => {
  if (!selectedBackend) {
    return;
  }

  if (selectedModule === 'channels') {
    loadChannels();
    return;
  }

  if (selectedModule === 'channels2') {
    const channels2 = window.VdrSuiteChannels2;

    if (channels2 && typeof channels2.refresh === 'function') {
      channels2.refresh();
    } else {
      renderSelectedModule(currentSnapshot || {});
    }

    return;
  }

  if (selectedModule === 'channelsort') {
    loadChannelSorter();
    return;
  }

  if (selectedModule === 'epg') {
    renderSelectedModule(currentSnapshot || {});
    return;
  }

  if (selectedModule === 'timers') {
    loadTimers();
    return;
  }

  if (selectedModule === 'searchtimers') {
    loadSearchTimers();
    return;
  }

  if (selectedModule === 'media-import') {
    // Navigation is independent of the Agent's transient capability read.
    // Backend changes and sign-out still reset module access explicitly.
    if (browserSessionFrontendActive && selectedEpgBackendId())
      renderSelectedModule(currentSnapshot || {});
    return;
  }

  loadBackendDetails(selectedBackend);
});

function loadBackendSelection() {
  const clientApi = frontendPlatformClientApi();

  if (!clientApi || typeof clientApi.fetchClientBackends !== 'function') {
    statusElement.hidden = false;
    statusElement.className = 'status error';
    statusElement.textContent = 'Backend-Auswahl konnte nicht geladen werden: Client API wrapper is not available';
    return;
  }

  clientApi.fetchClientBackends({
    cache: 'no-store',
    credentials: 'same-origin'
  })
    .then(data => {
      const backends = Array.isArray(data.backends) ? data.backends : [];
      statusElement.textContent = '';
      statusElement.hidden = true;
      backendsElement.replaceChildren();
      backends.forEach(backend => backendsElement.appendChild(renderBackend(backend)));
      if (backends.length > 0) {
        loadBackendDetails(backends[0]);
      }
    })
    .catch(error => {
      if (error && error.name === 'TypeError') reportConnectionUnavailable();
      statusElement.hidden = false;
      statusElement.className = 'status error';
      statusElement.textContent = 'Backend-Auswahl konnte nicht geladen werden: ' + error.message;
    });
}

let browserSessionFrontendActive = false;
let browserSessionFrontendBound = false;

function renderAuthenticationRequiredFrontend() {
  disposeNativeGuideSettings();
  dvbGuideOperations.clear();
  epgTimelineRead = null;
  epgTimelinePendingDomains.clear();
  epgLoadedBackendId = '';
  selectedEpgDetail = null;
  epgTimerDetailSyncInFlight = null;
  epgTimerDetailSyncPending = false;
  epgLiveTimerCache = [];
  closeHomeHevcStream();
  resetMediaImportVisibility(true);
  resetImageGalleryVisibility();
  resetMusicVisibility();
  resetIptvVisibility();
  resetWeatherVisibility();
  selectedBackendId = '';
  selectedBackend = null;
  currentSnapshot = null;
  currentChannels = null;
  currentEvents = null;
  currentTimers = null;
  currentTimersBackendId = '';
  timerLoadSequence += 1;
  timerReadInFlight = null;
  timerReadPending = false;
  currentTimerConflicts = null;
  currentSearchTimers = null;
  currentSearchTimersBackendId = '';
  searchTimerLoadSequence += 1;
  searchTimerReadInFlight = null;
  searchTimerLivePending = false;

  backendsElement.replaceChildren();
  refreshDetailButton.disabled = true;
  statusElement.hidden = true;
  detailMetaElement.className = 'detail-meta';
  detailMetaElement.textContent = 'Bitte anmelden, um VDR-Suite zu verwenden.';
  detailDataElement.replaceChildren();

  const message = document.createElement('div');
  message.className = 'media-home-state';
  message.textContent = 'Anmeldung erforderlich.';
  detailDataElement.appendChild(message);

  const additionalSections = document.querySelector(
    '[data-home-zone="additional-sections"]'
  );
  if (additionalSections &&
      typeof additionalSections.replaceChildren === 'function') {
    additionalSections.replaceChildren();
  }
}

function synchronizeBrowserSessionFrontend(sessionState) {
  const active = Boolean(sessionState && sessionState.authenticated);
  if (!active) {
    browserSessionFrontendActive = false;
    renderAuthenticationRequiredFrontend();
    return false;
  }

  if (browserSessionFrontendActive) {
    return true;
  }

  browserSessionFrontendActive = true;
  if (typeof markHomeStartup === 'function') markHomeStartup('session-ready');
  loadBackendSelection();
  return true;
}

function installBrowserSessionFrontendGate() {
  if (browserSessionFrontendBound) {
    return true;
  }

  const session = window.VdrSuiteBrowserSession;
  if (!session ||
      typeof session.subscribe !== 'function' ||
      typeof session.restore !== 'function') {
    renderAuthenticationRequiredFrontend();
    statusElement.hidden = false;
    statusElement.className = 'status error';
    statusElement.textContent =
      'Browser-Anmeldung ist nicht verfügbar. Backend-Inhalte bleiben gesperrt.';
    return false;
  }

  browserSessionFrontendBound = true;
  session.subscribe(synchronizeBrowserSessionFrontend);
  session.restore().catch(error => {
    reportConnectionUnavailable();
    browserSessionFrontendActive = false;
    renderAuthenticationRequiredFrontend();
    statusElement.hidden = false;
    statusElement.className = 'status error';
    statusElement.textContent =
      'Browser-Sitzung konnte nicht wiederhergestellt werden: ' +
      String(error && error.message || error);
  });
  return true;
}

installBrowserSessionFrontendGate();

// Phase 58.90b: integrated standalone pointer channel sorter.
// Stable version: drag only on the left handle, no post-move focus restore.

let channelSorterData = null;
let channelSorterBusy = false;
let channelSorterPointer = null;

function channelSorterBackendId() {
  if (typeof selectedEpgBackendId === 'function') {
    const backendId = selectedEpgBackendId();
    if (String(backendId || '').trim() !== '') {
      return String(backendId);
    }
  }

  if (typeof selectedBackendId !== 'undefined' && String(selectedBackendId || '').trim() !== '') {
    return String(selectedBackendId);
  }

  return 'default';
}

function channelSorterNumber(channel, fallback) {
  const value = Number(firstValue(channel, ['number', 'channelNumber', 'position'], fallback));
  return Number.isFinite(value) && value > 0 ? value : fallback;
}

function channelSorterTitle(channel, index) {
  return String(firstValue(
    channel,
    ['name', 'channelName', 'title', 'displayName', 'id', 'channelId'],
    'Kanal ' + String(index + 1)
  ));
}

function channelSorterId(channel) {
  return String(firstValue(channel, ['channelId', 'id', 'nativeId'], ''));
}

function channelSorterChannels(data) {
  return listFromResponse(data, 'channels')
    .slice()
    .sort((left, right) => {
      const numberDiff = channelSorterNumber(left, 999999) - channelSorterNumber(right, 999999);
      if (numberDiff !== 0) {
        return numberDiff;
      }

      return channelSorterTitle(left, 0).localeCompare(channelSorterTitle(right, 0), 'de-DE');
    });
}

function channelSorterSetStatus(message, error) {
  const status = document.querySelector('.channel-sorter-status');
  if (!status) {
    return;
  }

  status.textContent = message;
  status.classList.toggle('error', Boolean(error));
}

function channelSorterApiMove(sourceNumber, targetNumber) {
  const clientApi = frontendPlatformClientApi();

  if (!clientApi || typeof clientApi.fetchClientChannelMoveAction !== 'function') {
    return Promise.reject(new Error('Client API wrapper is not available'));
  }

  return clientApi.fetchClientChannelMoveAction({
    cache: 'no-store',
    credentials: 'same-origin',
    payload: {
      backendId: channelSorterBackendId(),
      sourceNumber: sourceNumber,
      targetNumber: targetNumber
    }
  })
    .then(data => {
      if (!data || data.success !== true) {
        const message = data && (data.message || data.error)
          ? data.message || data.error
          : 'Channel move action was rejected';
        throw new Error(message);
      }

      return data;
    });
}

function channelSorterClearDragVisuals() {
  document.querySelectorAll('.channel-sorter-card').forEach(card => {
    card.classList.remove('drag-source');
    card.classList.remove('drop-target');
  });

  const ghost = document.querySelector('.channel-sorter-ghost');
  if (ghost) {
    ghost.remove();
  }

  document.body.classList.remove('channel-sorter-dragging');
}

function channelSorterTargetAt(list, channels, clientX, clientY) {
  const element = document.elementFromPoint(clientX, clientY);
  const card = element ? element.closest('.channel-sorter-card') : null;

  if (!card || !list.contains(card)) {
    return null;
  }

  const index = Number(card.dataset.index);
  if (!Number.isFinite(index) || index < 0 || index >= channels.length) {
    return null;
  }

  return { card, index };
}

function channelSorterAutoScroll(list, clientY) {
  const rect = list.getBoundingClientRect();
  const edge = 76;
  const step = 24;

  if (clientY < rect.top + edge) {
    list.scrollTop = Math.max(0, list.scrollTop - step);
    return;
  }

  if (clientY > rect.bottom - edge) {
    list.scrollTop += step;
  }
}

function channelSorterFinishMove(source, targetIndex, channels) {
  if (!source || channelSorterBusy) {
    return;
  }

  if (targetIndex === source.index) {
    channelSorterSetStatus('Quelle und Ziel sind identisch.');
    return;
  }

  const targetChannel = channels[targetIndex];
  if (!targetChannel) {
    channelSorterSetStatus('Kein Ziel gewählt.', true);
    return;
  }

  const sourceNumber = channelSorterNumber(source.channel, source.index + 1);
  const targetNumber = channelSorterNumber(targetChannel, targetIndex + 1);
  const sourceTitle = channelSorterTitle(source.channel, source.index);
  const targetTitle = channelSorterTitle(targetChannel, targetIndex);

  if (sourceNumber === targetNumber) {
    channelSorterSetStatus('Quelle und Ziel sind identisch.');
    return;
  }

  const confirmed = window.confirm(
    'Kanal verschieben?\n\n' +
    sourceTitle + ' von Nr. ' + String(sourceNumber) +
    ' auf Position Nr. ' + String(targetNumber) + '.\n' +
    'Zielposition aktuell: ' + targetTitle + '.'
  );

  if (!confirmed) {
    channelSorterSetStatus('Verschieben abgebrochen.');
    return;
  }

  channelSorterBusy = true;
  channelSorterSetStatus(
    'Verschiebe ' + sourceTitle + ' von Nr. ' + String(sourceNumber) +
    ' auf Nr. ' + String(targetNumber) + '...'
  );

  channelSorterApiMove(sourceNumber, targetNumber)
    .then(() => {
      channelSorterBusy = false;
      channelSorterSetStatus('Kanal verschoben. Lade Kanalliste neu...');
      loadChannelSorter();
    })
    .catch(error => {
      channelSorterBusy = false;
      channelSorterSetStatus('Kanal konnte nicht verschoben werden: ' + error.message, true);
      renderChannelSorter(channelSorterData);
    });
}

function channelSorterBeginPointerDrag(event, card, channel, index, channels, list) {
  if (channelSorterBusy || channelSorterPointer) {
    return;
  }

  if (event.pointerType === 'mouse' && event.button !== undefined && event.button !== 0) {
    return;
  }

  event.preventDefault();
  event.stopPropagation();

  channelSorterClearDragVisuals();

  const rect = card.getBoundingClientRect();
  const ghost = card.cloneNode(true);
  const offsetX = event.clientX - rect.left;
  const offsetY = event.clientY - rect.top;

  let targetIndex = index;

  channelSorterPointer = {
    pointerId: event.pointerId,
    channel,
    index,
    card,
    ghost
  };

  ghost.classList.add('channel-sorter-ghost');
  ghost.style.width = String(rect.width) + 'px';
  ghost.style.height = String(rect.height) + 'px';
  ghost.style.left = String(rect.left) + 'px';
  ghost.style.top = String(rect.top) + 'px';

  document.body.appendChild(ghost);
  document.body.classList.add('channel-sorter-dragging');
  card.classList.add('drag-source');

  if (card.setPointerCapture && event.pointerId !== undefined) {
    try {
      card.setPointerCapture(event.pointerId);
    } catch (captureError) {
      (void captureError);
    }
  }

  const moveGhost = moveEvent => {
    ghost.style.left = String(moveEvent.clientX - offsetX) + 'px';
    ghost.style.top = String(moveEvent.clientY - offsetY) + 'px';
  };

  const updateTarget = moveEvent => {
    moveGhost(moveEvent);
    channelSorterAutoScroll(list, moveEvent.clientY);

    list.querySelectorAll('.channel-sorter-card').forEach(item => {
      item.classList.remove('drop-target');
    });

    const hit = channelSorterTargetAt(list, channels, moveEvent.clientX, moveEvent.clientY);
    if (!hit || hit.index === index) {
      targetIndex = index;
      return;
    }

    targetIndex = hit.index;
    hit.card.classList.add('drop-target');

    const sourceTitle = channelSorterTitle(channel, index);
    const targetTitle = channelSorterTitle(channels[targetIndex], targetIndex);
    channelSorterSetStatus(sourceTitle + ' → Zielposition: ' + targetTitle);
  };

  const cleanup = () => {
    document.removeEventListener('pointermove', onPointerMove, true);
    document.removeEventListener('pointerup', onPointerUp, true);
    document.removeEventListener('pointercancel', onPointerCancel, true);

    if (card.releasePointerCapture && event.pointerId !== undefined) {
      try {
        card.releasePointerCapture(event.pointerId);
      } catch (releaseError) {
        (void releaseError);
      }
    }

    channelSorterClearDragVisuals();
    channelSorterPointer = null;
  };

  const onPointerMove = moveEvent => {
    if (!channelSorterPointer || moveEvent.pointerId !== channelSorterPointer.pointerId) {
      return;
    }

    moveEvent.preventDefault();
    moveEvent.stopPropagation();
    updateTarget(moveEvent);
  };

  const onPointerUp = upEvent => {
    if (!channelSorterPointer || upEvent.pointerId !== channelSorterPointer.pointerId) {
      return;
    }

    upEvent.preventDefault();
    upEvent.stopPropagation();

    updateTarget(upEvent);
    cleanup();

    channelSorterFinishMove({ channel, index }, targetIndex, channels);
  };

  const onPointerCancel = cancelEvent => {
    if (!channelSorterPointer || cancelEvent.pointerId !== channelSorterPointer.pointerId) {
      return;
    }

    cancelEvent.preventDefault();
    cancelEvent.stopPropagation();

    cleanup();
    channelSorterSetStatus('Verschieben abgebrochen.');
  };

  document.addEventListener('pointermove', onPointerMove, true);
  document.addEventListener('pointerup', onPointerUp, true);
  document.addEventListener('pointercancel', onPointerCancel, true);

  moveGhost(event);
  channelSorterSetStatus(
    'Quelle: ' + channelSorterTitle(channel, index) +
    '. Auf Zielkachel loslassen.'
  );
}

function createChannelSorterCard(channel, index, channels, list) {
  const card = document.createElement('article');
  card.className = 'channel-sorter-card';
  card.dataset.index = String(index);
  card.dataset.number = String(channelSorterNumber(channel, index + 1));
  card.tabIndex = 0;
  card.setAttribute('role', 'button');
  card.setAttribute('aria-label', channelSorterTitle(channel, index) + ' verschieben');

  card.addEventListener('dragstart', event => {
    event.preventDefault();
  }, true);

  const handle = addText(document.createElement('div'), '↕');
  handle.className = 'channel-sorter-handle';
  handle.setAttribute('aria-label', channelSorterTitle(channel, index) + ' ziehen');
  handle.addEventListener('pointerdown', event => {
    channelSorterBeginPointerDrag(event, card, channel, index, channels, list);
  }, { passive: false });
  card.appendChild(handle);

  const title = channelSorterTitle(channel, index);
  const channelId = channelSorterId(channel);

  if (typeof createChannelLogoElement === 'function') {
    const logo = createChannelLogoElement(title, channelId);
    logo.classList.add('epg-channel-logo');
    card.appendChild(logo);
  }

  const text = document.createElement('div');
  text.className = 'channel-sorter-text';

  const name = addText(document.createElement('div'), title);
  name.className = 'channel-sorter-title';
  text.appendChild(name);

  const meta = addText(
    document.createElement('div'),
    'Nr. ' + String(channelSorterNumber(channel, index + 1)) + ' · ' + String(channelId || '-')
  );
  meta.className = 'channel-sorter-meta';
  text.appendChild(meta);

  card.appendChild(text);

  return card;
}

function renderChannelSorter(data) {
  channelSorterData = data;

  const channels = channelSorterChannels(data);
  detailDataElement.replaceChildren();

  const shell = document.createElement('section');
  shell.className = 'channel-sorter-shell';

  const intro = document.createElement('article');
  intro.className = 'module-placeholder channel-sorter-intro';
  intro.appendChild(addText(document.createElement('h3'), 'Kanäle sortieren'));
  intro.appendChild(addText(
    document.createElement('p'),
    'Eigenständige Sortieroberfläche. Am linken ↕-Griff ziehen; auf dem Rest der Liste normal scrollen.'
  ));

  const toolbar = document.createElement('div');
  toolbar.className = 'channel-sorter-toolbar';

  const reload = document.createElement('button');
  reload.type = 'button';
  reload.textContent = 'Neu laden';
  reload.disabled = channelSorterBusy;
  reload.addEventListener('click', () => loadChannelSorter());
  toolbar.appendChild(reload);

  const status = addText(
    document.createElement('span'),
    channels.length === 0
      ? 'Keine Kanäle gefunden.'
      : String(channels.length) + ' Kanäle geladen.'
  );
  status.className = 'channel-sorter-status';
  toolbar.appendChild(status);

  intro.appendChild(toolbar);
  shell.appendChild(intro);

  if (channels.length === 0) {
    const empty = document.createElement('article');
    empty.className = 'module-placeholder';
    empty.appendChild(addText(document.createElement('h3'), 'Keine Kanäle gefunden'));
    empty.appendChild(addText(document.createElement('p'), 'Der Endpunkt /api/vdr/channels hat keine Kanäle geliefert.'));
    shell.appendChild(empty);
    detailDataElement.appendChild(shell);
    return;
  }

  const list = document.createElement('section');
  list.className = 'channel-sorter-list';
  list.setAttribute('aria-label', 'Kanalliste sortieren');

  channels.forEach((channel, index) => {
    list.appendChild(createChannelSorterCard(channel, index, channels, list));
  });

  shell.appendChild(list);
  detailDataElement.appendChild(shell);
}

function loadChannelSorter() {
  renderModuleLoading('Kanäle sortieren', 'Lade Kanalliste für Sortierung...');

  const backendId = channelSorterBackendId();
  const clientApi = frontendPlatformClientApi();

  if (!clientApi || typeof clientApi.fetchClientChannels !== 'function') {
    channelSorterData = null;
    renderModuleError(
      'Kanalsortierer konnte nicht geladen werden',
      new Error('Client API wrapper is not available')
    );
    return;
  }

  clientApi.fetchClientChannels({
    query: {
      backend: backendId,
      _: String(Date.now())
    },
    compactCatalog: true,
    cache: 'no-store',
    credentials: 'same-origin'
  })
    .then(data => {
      channelSorterData = data;
      currentChannels = data;
      renderChannelSorter(data);
    })
    .catch(error => {
      channelSorterData = null;
      renderModuleError('Kanalsortierer konnte nicht geladen werden', error);
    });
}