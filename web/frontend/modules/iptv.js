(function (global) {
  'use strict';
  function element(doc, tag, text) {
    const e=doc.createElement(tag); if(text!==undefined)e.textContent=text; return e;
  }
  function button(doc,text,action) {
    const e=element(doc,'button',text);e.type='button';e.addEventListener('click',action);return e;
  }
  function option(doc,value,text) {
    const e=element(doc,'option',text);e.value=value;return e;
  }
  function field(doc,label,input) {
    const e=element(doc,'label',label+' ');e.appendChild(input);return e;
  }
  function message(error) {return Number.isInteger(error&&error.status)?'HTTP '+error.status:'Anfrage fehlgeschlagen';}
  function listen(source,type,fn) {if(source)source.addEventListener(type,fn);}
  function close(source) {if(source)source.close();}
  // Prefer the shared frontend subscription where it exists. Otherwise use
  // the existing authorized SSE route and public URL adapter, not polling.
  function catalogEvents() {
    const client=global.VdrSuiteClientApi;
    if(client&&typeof client.createClientLiveUpdateSource==='function')return client.createClientLiveUpdateSource();
    return typeof global.EventSource==='function'?new global.EventSource('/api/v1/browser/events'):null;
  }
  function operationEvents(id) {
    if(typeof id!=='string'||!/^op_[0-9a-f]{32}$/.test(id))return null;
    const client=global.VdrSuiteClientApi;
    if(client&&typeof client.createClientOperationUpdateSource==='function')return client.createClientOperationUpdateSource(id);
    return typeof global.EventSource==='function'?new global.EventSource('/api/v1/operations/'+id+'/events'):null;
  }
  function refreshKey() {
    if(global.crypto&&typeof global.crypto.randomUUID==='function')return global.crypto.randomUUID();
    if(!global.crypto||typeof global.crypto.getRandomValues!=='function')throw new Error('Secure random unavailable');
    return 'iptv-'+Array.from(global.crypto.getRandomValues(new Uint8Array(16)),b=>b.toString(16).padStart(2,'0')).join('');
  }
  function clientOptions(options,signal) {return {backendId:options.backendId,cache:'no-store',signal};}
  function mount(parent,options) {
    const doc=parent.ownerDocument,api=options.api;
    const root=element(doc,'section');root.className='module-placeholder';
    const heading=element(doc,'h3','IPTV'),status=element(doc,'p','Lade IPTV …');status.setAttribute('role','status');
    const source=element(doc,'select'),group=element(doc,'select'),search=element(doc,'input');
    search.type='search';search.maxLength=256;search.placeholder='Sender suchen';
    const groupsNext=button(doc,'Weitere Gruppen',()=>loadGroups(groupCursor));
    const channelsNext=button(doc,'Weitere Sender',()=>loadChannels(channelCursor));
    const apply=button(doc,'Suchen',()=>loadPages());
    const quality=element(doc,'select');
    quality.appendChild(option(doc,'auto','Automatisch'));
    quality.appendChild(option(doc,'720p','720p bevorzugen'));
    quality.appendChild(option(doc,'480p','480p bevorzugen'));
    quality.value='auto';
    const list=element(doc,'ul'),playerHost=element(doc,'div');
    const stopButton=button(doc,'Wiedergabe stoppen',()=>stopPlayback());
    stopButton.hidden=true;
    root.appendChild(heading);root.appendChild(status);root.appendChild(field(doc,'Playlist',source));
    root.appendChild(field(doc,'Gruppe',group));root.appendChild(groupsNext);
    root.appendChild(field(doc,'Suche',search));root.appendChild(apply);
    root.appendChild(field(doc,'HLS-Qualität beim Senderstart',quality));
    root.appendChild(playerHost);root.appendChild(stopButton);root.appendChild(list);root.appendChild(channelsNext);
    parent.replaceChildren(root);
    let disposed=false,libraryEpoch=0,pageEpoch=0,groupEpoch=0,channelEpoch=0,libraryAbort=null,pageAbort=null;
    let sources=[],selected=null,filter=null,query='',groupCursor=null,channelCursor=null;
    const current=()=>!disposed&&root.isConnected!==false;
    let playback=null,playbackEpoch=0,closing=Promise.resolve();
    function stopPlayback() {
      ++playbackEpoch;
      const old=playback;playback=null;playerHost.replaceChildren();stopButton.hidden=true;
      if(old)closing=Promise.resolve(old.destroy()).catch(()=>null);
      return closing;
    }
    function playable(selection,item) {
      return !!selection.catalogCurrent && ['live','unknown'].includes(item.kind) &&
        /^[0-9a-f]{32}$/.test(selection.sourceId) && /^[0-9a-f]{32}$/.test(selection.generation) &&
        /^iptv_[0-9a-f]{32}$/.test(item.entryId) &&
        global.VdrSuiteLivePlayback && typeof global.VdrSuiteLivePlayback.createLivePanel==='function';
    }
    async function play(selection,item) {
      if(!current()||selected!==selection||!playable(selection,item))return;
      const stopped=stopPlayback(),epoch=playbackEpoch;
      await stopped;
      if(!current()||epoch!==playbackEpoch||selected!==selection)return;
      const id='iptv:'+selection.sourceId+':'+selection.generation+':'+item.entryId;
      playback=global.VdrSuiteLivePlayback.createLivePanel({channelId:id,name:item.name},options.backendId,{iptv:true,hlsQuality:quality.value});
      playerHost.replaceChildren(playback.element);stopButton.hidden=false;
      void playback.start();
    }
    function clearPages() {
      ++pageEpoch;++groupEpoch;++channelEpoch;if(pageAbort)pageAbort.abort();pageAbort=new AbortController();
      group.replaceChildren(option(doc,'all','Alle Gruppen'));group.value='all';
      list.replaceChildren();groupsNext.disabled=true;channelsNext.disabled=true;groupCursor=null;channelCursor=null;
    }
    function pageQuery() {return {sourceId:selected.sourceId,generation:selected.generation,search:query,limit:50};}
    async function loadGroups(after) {
      if(!current()||!selected||!selected.generation)return;
      const epoch=pageEpoch,request=++groupEpoch,selection=selected;groupsNext.disabled=true;
      try {
        const data=await api.getIptvGroups({...clientOptions(options,pageAbort.signal),query:{...pageQuery(),...(after!==null?{after}:{})}});
        if(!current()||epoch!==pageEpoch||request!==groupEpoch||selected!==selection)return;
        if(data.sourceId!==selection.sourceId||data.generation!==selection.generation)return;
        const choices=[option(doc,'all','Alle Gruppen')];
        if(filter!==null&&!data.items.some(item=>item.name===filter))choices.push(option(doc,'g:'+filter,filter||'Ohne Gruppe'));
        for(const item of data.items)choices.push(option(doc,'g:'+item.name,(item.name||'Ohne Gruppe')+' ('+item.count+')'));
        group.replaceChildren(...choices);group.value=filter===null?'all':'g:'+filter;
        groupCursor=data.nextAfter;groupsNext.disabled=groupCursor===null;
      } catch(error) {if(current()&&epoch===pageEpoch&&request===groupEpoch)status.textContent=message(error);}
    }
    async function loadChannels(after) {
      if(!current()||!selected||!selected.generation)return;
      const epoch=pageEpoch,request=++channelEpoch,selection=selected;channelsNext.disabled=true;
      try {
        const data=await api.getIptvChannels({...clientOptions(options,pageAbort.signal),query:{...pageQuery(),...(filter!==null?{group:filter}:{}),...(after!==null?{after}:{})}});
        if(!current()||epoch!==pageEpoch||request!==channelEpoch||selected!==selection)return;
        if(data.sourceId!==selection.sourceId||data.generation!==selection.generation)return;
        list.replaceChildren(...data.items.map(item=>{
          const row=element(doc,'li');
          row.appendChild(playable(selection,item)?button(doc,item.name,()=>void play(selection,item)):element(doc,'span',item.name));
          return row;
        }));
        channelCursor=data.nextAfter;channelsNext.disabled=channelCursor===null;
        status.textContent=(selection.catalogCurrent?'':'Bisheriger Katalog – Aktualisierung erforderlich. ')+
          (data.items.length?data.items.length+' Sender auf dieser Seite':'Keine Sender auf dieser Seite');
      } catch(error) {if(current()&&epoch===pageEpoch&&request===channelEpoch)status.textContent=message(error);}
    }
    function loadPages() {
      clearPages();query=search.value||'';
      if(!selected||!selected.generation){status.textContent='Noch kein importierter Katalog.';return;}
      void loadGroups(null);void loadChannels(null);
    }
    async function reload() {
      if(!current())return;const epoch=++libraryEpoch;if(libraryAbort)libraryAbort.abort();libraryAbort=new AbortController();
      try {
        const data=await api.getIptvLibrary(clientOptions(options,libraryAbort.signal));
        if(!current()||epoch!==libraryEpoch||data.backendId!==options.backendId)return;
        if(!data.enabled){void stopPlayback();clearPages();source.replaceChildren();sources=[];selected=null;status.textContent='IPTV ist deaktiviert.';if(options.onRevoked)options.onRevoked();return;}
        const previous=selected;sources=data.sources;selected=sources.find(item=>previous&&item.sourceId===previous.sourceId)||sources[0]||null;
        if(!previous||!selected||previous.sourceId!==selected.sourceId)filter=null;
        if(!selected||!selected.catalogCurrent||previous&&
          (previous.sourceId!==selected.sourceId||previous.generation!==selected.generation))void stopPlayback();
        source.replaceChildren(...sources.map(item=>option(doc,item.sourceId,item.name)));source.value=selected?selected.sourceId:'';
        loadPages();
      } catch(error) {if(current()&&epoch===libraryEpoch){clearPages();status.textContent=message(error);if([401,403,404].includes(error.status)){void stopPlayback();if(options.onRevoked)options.onRevoked();}}}
    }
    source.addEventListener('change',()=>{void stopPlayback();selected=sources.find(item=>item.sourceId===source.value)||null;filter=null;loadPages();});
    group.addEventListener('change',()=>{filter=group.value==='all'?null:group.value.slice(2);list.replaceChildren();void loadChannels(null);});
    search.addEventListener('keydown',event=>{if(event.key==='Enter'){event.preventDefault();loadPages();}});
    const stream=options.createSource?options.createSource():null;
    listen(stream,'update',event=>{try{const data=JSON.parse(event.data);if(data.backendId===options.backendId&&data.changedDomains.includes('iptv'))void reload();}catch(_){}});
    listen(stream,'resync',()=>void reload());
    void reload();
    return {dispose(){disposed=true;++libraryEpoch;void stopPlayback();clearPages();if(libraryAbort)libraryAbort.abort();close(stream);parent.replaceChildren();},reload};
  }
  // Xtream's playlist export uses the existing private M3U source contract.
  function xtreamExport(server,user,password,output) {
    if(!/^https?:\/\/[^/]/i.test(server)||/[\s\\?#@\x00-\x1f\x7f]/.test(server)||
        !user.trim()||!password||!['ts','m3u8'].includes(output))return '';
    try {
      const endpoint=new URL(server);
      endpoint.pathname=endpoint.pathname.replace(/\/+$/,'')+'/get.php';
      return endpoint.href+'?username='+encodeURIComponent(user)+'&password='+encodeURIComponent(password)+
        '&type=m3u_plus&output='+output;
    } catch {return '';}
  }
  function accountSummary(source) {
    if(!source||source.kind!=='xtream')return '';
    const a=source.account;
    if(!a)return 'Xtream-Kontodaten werden beim Aktualisieren der Playlist abgerufen.';
    const labels={active:'Aktiv',expired:'Abgelaufen',banned:'Gesperrt',disabled:'Deaktiviert',
      denied:'Anmeldung abgelehnt',unavailable:'Kontodaten nicht verfügbar',unknown:'Status unbekannt'};
    const date=seconds=>new Date(seconds*1000).toLocaleString('de-DE');
    const parts=['Xtream-Konto: '+(labels[a.state]||labels.unknown)];
    if(a.expiresAt>0&&a.expiresAt<=8640000000000)parts.push('Gültig bis '+date(a.expiresAt));
    if(a.activeConnections!=null||a.maxConnections!=null)
      parts.push('Verbindungen: '+(a.activeConnections??'–')+' von '+(a.maxConnections??'–'));
    const formats=[a.ts?'MPEG-TS':'',a.hls?'HLS':''].filter(Boolean);
    if(formats.length)parts.push(formats.join(', '));
    if(a.categoryCount!=null)parts.push('Live-Kategorien: '+a.categoryCount);
    if(a.checkedAt)parts.push('Stand: '+date(a.checkedAt));
    return parts.join(' · ');
  }
  function renderSettings(parent,options) {
    const doc=parent.ownerDocument,api=options.api;
    const title=element(doc,'h3','IPTV'),status=element(doc,'p','Lade Quellen …');status.setAttribute('role','status');
    const activate=button(doc,'',()=>changeActivation());const picker=element(doc,'select');
    const name=element(doc,'input'),url=element(doc,'input');name.maxLength=256;url.type='password';url.autocomplete='off';url.placeholder='M3U-URL (auch mit Zugangsdaten)';
    const mode=element(doc,'select'),server=element(doc,'input'),user=element(doc,'input'),password=element(doc,'input');
    mode.appendChild(option(doc,'m3u','M3U-URL'));mode.appendChild(option(doc,'xtream','Xtream Codes (M3U Plus)'));
    server.placeholder='https://anbieter.example:8443';user.type=password.type='password';
    for(const input of [server,user,password])input.autocomplete='off';
    const output=element(doc,'select');output.appendChild(option(doc,'ts','MPEG-TS'));output.appendChild(option(doc,'m3u8','HLS'));
    const direct=field(doc,'M3U-URL',url),xtream=element(doc,'div');
    for(const node of [field(doc,'Server-Adresse',server),field(doc,'Benutzername',user),field(doc,'Passwort',password),
      field(doc,'Ausgabe',output),element(doc,'p','Der Anbieter muss M3U Plus unterstützen. Bei HTTP werden Zugangsdaten unverschlüsselt übertragen.')])xtream.appendChild(node);
    function clearInputs(){url.value=server.value=user.value=password.value='';output.value='ts';}
    function switchMode(){clearInputs();direct.hidden=mode.value==='xtream';xtream.hidden=!direct.hidden;}
    mode.addEventListener('change',switchMode);
    const save=button(doc,'Quelle speichern',()=>saveSource());const refresh=button(doc,'Playlist aktualisieren',()=>submit());
    const reloadButton=button(doc,'Quellen neu laden',()=>{if(operationId)void readOperation();else void reload(selected&&selected.sourceId);});const opStatus=element(doc,'p','');opStatus.setAttribute('role','status');
    const account=element(doc,'p');account.setAttribute('role','status');
    for(const node of [title,activate,status,field(doc,'Quelle',picker),account,field(doc,'Name',name),field(doc,'Eingabe',mode),direct,xtream,save,refresh,reloadButton,opStatus])parent.appendChild(node);
    let activation=options.activation,sources=[],selected=null,busy=false,operationId='',operationStream=null,disposed=false,epoch=0;
    const current=()=>!disposed&&parent.isConnected!==false;
    const headers=()=>options.mutationHeaders?options.mutationHeaders():{};
    function controls(){activate.textContent=activation.desiredEnabled?'Deaktivieren':'Aktivieren';activate.disabled=busy;save.disabled=busy;refresh.disabled=busy||!selected||!activation.desiredEnabled||!!operationId;for(const e of [picker,mode,name,url,server,user,password,output,reloadButton])e.disabled=busy;}
    function select(id){selected=sources.find(item=>item.sourceId===id)||null;name.value=selected?selected.name:'';mode.value=selected&&selected.kind==='xtream'?'xtream':'m3u';
      account.textContent=accountSummary(selected);account.hidden=!account.textContent;switchMode();controls();}
    async function reload(preferred){const request=++epoch;try{const data=await api.getIptvSources(clientOptions(options));if(!current()||request!==epoch||data.backendId!==options.backendId)return;
      sources=data.sources;picker.replaceChildren(option(doc,'','Neue Quelle'),...sources.map(item=>option(doc,item.sourceId,item.name+(item.catalogCurrent?'':' – nicht aktuell'))));
      picker.value=preferred||'';select(picker.value);status.textContent=sources.length+' Quellen';
    }catch(error){if(current()&&request===epoch)status.textContent=message(error);}}
    async function changeActivation(){if(!current()||busy)return;busy=true;controls();try{const result=await options.setActivation(activation.revision,!activation.desiredEnabled);if(!current())return;activation=result;status.textContent='Aktivierung gespeichert';if(options.onActivationChanged)options.onActivationChanged();}catch(error){if(current())status.textContent=message(error);}finally{busy=false;if(current())controls();}}
    async function saveSource(){if(!current()||busy)return;
      const useXtream=mode.value==='xtream';
      const input=useXtream?xtreamExport(server.value.trim(),user.value,password.value,output.value):url.value;
      if(!name.value.trim()||!input){status.textContent=useXtream?'Name, HTTP(S)-Server ohne Abfrage, Benutzername und Passwort erforderlich.':'Name und M3U-URL erforderlich.';return;}
      busy=true;controls();try{
      const result=await api.saveIptvSource({...clientOptions(options),headers:headers()},{sourceId:selected?selected.sourceId:'',expectedRevision:selected?selected.revision:0,name:name.value,kind:useXtream?'xtream':'m3u-url',input});
      clearInputs();if(!current())return;await reload(result.sourceId);
    }catch(error){if(current())status.textContent=message(error);}finally{busy=false;if(current())controls();}}
    async function readOperation(){const id=operationId;if(!current()||!id)return;try{const response=await api.getOperation({operationId:id,cache:'no-store'});if(!current()||operationId!==id)return;const data=response.data;
      if(!data||data.operationId!==id||data.backendId!==options.backendId)return;
      if(['accepted','queued','dispatching','executed_unverified'].includes(data.state)){opStatus.textContent='Playlist wird aktualisiert …';return;}
      operationId='';close(operationStream);operationStream=null;opStatus.textContent=data.state==='succeeded'?'Playlist aktualisiert.':data.state==='outcome_unknown'?'Ergebnis nicht bestätigt.':'Aktualisierung fehlgeschlagen. Bisheriger Katalog bleibt erhalten.';controls();await reload(selected&&selected.sourceId);
    }catch(error){if(current()&&operationId===id)opStatus.textContent='Auftragsstatus nicht verfügbar. '+message(error);}}
    async function submit(){if(!current()||busy||operationId||!selected||!activation.desiredEnabled)return;busy=true;controls();try{
      const key=refreshKey();const result=await api.refreshIptvSource({...clientOptions(options),headers:headers(),idempotencyKey:key},{sourceId:selected.sourceId,expectedRevision:selected.revision});
      if(!current())return;operationId=result.operationId;opStatus.textContent='Playlist wird aktualisiert …';
      operationStream=options.createOperationSource?options.createOperationSource(operationId):null;
      if(operationStream){operationStream.onopen=()=>void readOperation();listen(operationStream,'operation',event=>{try{if(JSON.parse(event.data).operationId===operationId)void readOperation();}catch(_){}});listen(operationStream,'resync',()=>void readOperation());}
      await readOperation();
    }catch(error){if(current())opStatus.textContent=message(error);}finally{busy=false;if(current())controls();}}
    picker.addEventListener('change',()=>select(picker.value));
    switchMode();controls();void reload();
    return {dispose(){disposed=true;++epoch;clearInputs();close(operationStream);operationStream=null;}};
  }
  global.VdrSuiteIptv=Object.freeze({mount,renderSettings,catalogEvents,operationEvents});
})(window);
