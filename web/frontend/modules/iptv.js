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
  const labels={general:'Allgemein',undefined:'Ohne Kategorie',news:'Nachrichten',entertainment:'Unterhaltung',
    animation:'Animation',movies:'Filme',series:'Serien',music:'Musik',religious:'Religion',documentary:'Dokumentation',
    education:'Bildung',sports:'Sport',kids:'Kinder',shop:'Einkaufen',shopping:'Einkaufen',comedy:'Komödie',
    travel:'Reisen',science:'Wissenschaft',culture:'Kultur',business:'Wirtschaft',weather:'Wetter',cooking:'Kochen'};
  function groupLabel(value){
    if(!value)return 'Ohne Gruppe';
    return value.split(';').map(part=>{
      const key=part.trim().toLowerCase();
      return Object.prototype.hasOwnProperty.call(labels,key)?labels[key]:part.trim();
    }).join(' · ');
  }
  function matchText(match){
    if(!match)return 'Noch kein Vorschlag';
    const labels={manual:'Manuell zugeordnet',strong:'Treffer',suggested:'Vorschlag',
      weak:'Unsicher, nur Name',ambiguous:'Mehrdeutig',none:'Kein Katalogtreffer'};
    const names=match.candidates.map(c=>c.name+(c.feedName?' · '+c.feedName:'')+' ('+c.channelId+')');
    return (labels[match.match]||'Unbekannt')+(names.length?': '+names.join(', '):'');
  }
  function storedIds(key){
    try{
      const ids=JSON.parse(global.localStorage.getItem(key)||'[]');
      if(Array.isArray(ids))return ids.filter(id=>typeof id==='string'&&/^iptv_[0-9a-f]{32}$/.test(id)).slice(0,100);
    }catch(_){}
    return [];
  }
  // The catalog sorts by provider position. Reassemble only authorized results
  // in the browser's order, even when favorites span two API pages.
  async function orderedStations(options,query,ids,signal,valid){
    const found=new Map();
    for(let i=0;i<ids.length;i+=50){
      const batch=ids.slice(i,i+50);
      const data=await options.api.getIptvChannels({...clientOptions(options,signal),
        query:{...query,limit:50,entries:batch.map(id=>id.slice(5)).join(',')}});
      if(!valid()||signal?.aborted)return null;
      if(data.sourceId!==query.sourceId||data.generation!==query.generation)return null;
      for(const item of data.items)if(batch.includes(item.entryId)&&['live','unknown'].includes(item.kind))
        found.set(item.entryId,item);
    }
    const items=ids.map(id=>found.get(id)).filter(Boolean);
    return {sourceId:query.sourceId,generation:query.generation,items,total:items.length,nextAfter:null};
  }
  async function homeFavorites(host,options,open){
    const api=options.api,doc=host.ownerDocument;
    const valid=()=>host.isConnected!==false&&options.current()&&!options.signal?.aborted;
    const guide=guidePreview(options,doc,valid,true);
    options.signal?.addEventListener('abort',guide.disposeGuide,{once:true});
    try{
      const library=await api.getIptvLibrary(clientOptions(options,options.signal));
      if(!valid()||!library.enabled||library.backendId!==options.backendId)return;
      for(const source of library.sources){
        if(!valid())return;
        if(!source.catalogCurrent)continue;
        const {sourceId,generation}=source;
        const ids=storedIds('vdr-suite.iptv.favorites.v1.'+options.backendId+'.'+sourceId);
        if(!ids.length)continue;
        const data=await orderedStations(options,{sourceId,generation},[...new Set(ids)],options.signal,valid);
        if(!data||!valid())return;
        for(const item of data.items){
          if(!ids.includes(item.entryId)||!['live','unknown'].includes(item.kind))continue;
          const link=button(doc,'',()=>{if(valid())open({sourceId,generation,entryId:item.entryId});});
          link.className='iptv-home-tile';
          const title=item.name.replace(/(?:\s*(?:\(\d+p\)|\[Geo-blocked\]|\[Not 24\/7\]))+$/i,'').trim()||item.name;
          const logo=element(doc,'span',title.slice(0,1));
          logo.className='iptv-badge';logo.setAttribute('aria-hidden','true');
          if(typeof global.createChannelLogoElement==='function')
            logo.replaceChildren(global.createChannelLogoElement(title,item.nativeChannelId||'',true,item.logoUrl));
          link.appendChild(logo);
          const caption=element(doc,'span',title);
          caption.appendChild(element(doc,'small',source.name));
          link.appendChild(caption);
          link.appendChild(element(doc,'span','★'));
          link.title=source.name;
          const info=element(doc,'span');info.className='iptv-guide';
          link.appendChild(info);
          host.appendChild(link);
          options.onFavorites?.();
          guide.enqueue(info,item,valid);
        }
      }
    }catch(_){/* The IPTV shortcut remains available when the preview cannot load. */}
  }
  function stationKey(name){
    return name.replace(/(?:\s+(?:HD|SD|UHD|\(\d+p\)|\[Geo-blocked\]|\[Not 24\/7\]))+$/i,'').trim().toLowerCase();
  }
  // A name alone is not sender identity. A known feed must agree exactly,
  // including the distinction between an unspecified feed and a regional ID.
  function catalogIdentity(item){
    const match=item?.catalog;
    if(!match||!['manual','strong'].includes(match.match)||match.total!==1||
       !Array.isArray(match.candidates)||match.candidates.length!==1)return null;
    const candidate=match.candidates[0];
    if(!candidate||typeof candidate.channelId!=='string'||!candidate.channelId||
       typeof candidate.feedId!=='string')return null;
    return {key:JSON.stringify([candidate.channelId,candidate.feedId]),name:typeof candidate.name==='string'?candidate.name:''};
  }
  const nativeGuide=item=>/^I-1-[1-6][0-9]{4}-1$/.test(item.nativeChannelId);
  function guideKey(name){
    const key=stationKey(name).normalize('NFD').replace(/[\u0300-\u036f]/g,'')
      .replace(/ß/g,'ss').replace(/\s*\(germany\)$/,'').replace(/[-.\s]+/g,' ').trim();
    const regional=key.match(/^(swr|rbb|ndr|wdr|mdr|br|hr)(?: fernsehen| fs)?(?: hd| sd)?(?: (.+))?$/);
    if(regional){
      const [,network,region='']=regional;
      const aliases={
        swr:{'baden wurttemberg':'bw','rheinland pfalz':'rp'},
        ndr:{'mecklenburg vorpommern':'mv','schleswig holstein':'sh',niedersachsen:'nds',hamburg:'hh'},
        wdr:{koln:'koeln',dusseldorf:'duesseldorf',munster:'muenster'},
        mdr:{'sachsen anhalt':'st','s anhalt':'st',sachsen:'sn',thuringen:'th'},
        br:{sud:'sued'}
      };
      const names=aliases[network];
      return network+' '+(names&&Object.prototype.hasOwnProperty.call(names,region)?names[region]:region);
    }
    const aliases={'rtl zwei':'rtl2','rtl ii':'rtl2','pro sieben':'prosieben','kabel 1':'kabel eins',
      'ard alpha':'ardalpha','n tv':'ntv','zdf neo':'zdfneo','zdf info':'zdfinfo','tagesschau 24':'tagesschau24'};
    return Object.prototype.hasOwnProperty.call(aliases,key)?aliases[key]:key;
  }
  function guidePreview(options,doc,current,compact=false){
    // A name match is only a display hint. Never pass it to timer or import actions.
    const api=options.api;
    const enqueue=(info,item,valid,signal=guideOwner.signal)=>{
      if(typeof api.getEpgNowNext!=='function'||!valid())return;
      queue.push({valid,args:[info,item,valid,signal]});drain();
    };
    let channelIndex=null;
    const guideOwner=new AbortController(),pending=new Map(),queue=[];
    let running=0;
    async function indexChannels(){
      const names=new Map(),seen=new Set(),cursors=new Set();
      let cursor;
      do{
        const page=await api.getChannels({...clientOptions(options,guideOwner.signal),
          query:{backendIds:[options.backendId],limit:100,sort:'backendId,channelNumber,channelId',order:'asc',cursor}});
        if(!current()||page.meta?.partial!==false||
          (page.meta.sources&&(!Array.isArray(page.meta.sources)||page.meta.sources.length!==1||
            page.meta.sources[0].backendId!==options.backendId||page.meta.sources[0].state!=='ok'))||typeof page.page?.hasMore!=='boolean'||
          !Array.isArray(page.items)||page.items.length>100)return null;
        for(const row of page.items){
          if(row.backendId!==options.backendId||typeof row.channelId!=='string'||!row.channelId||
            seen.has(row.channelId)||typeof row.name!=='string')return null;
          seen.add(row.channelId);
          const key=guideKey(row.name);
          if(key)names.set(key,names.has(key)?null:row.channelId);
        }
        if(!page.page.hasMore)return names;
        cursor=page.page.nextCursor;
        if(!cursor||typeof cursor!=='string'||cursors.has(cursor))return null;
        cursors.add(cursor);
      }while(current()&&cursors.size<500);
      return null;
    }
    function drain(){
      while(running<3&&queue.length){
        const job=queue.shift();
        if(!job.valid())continue;
        running++;
        preview(...job.args).finally(()=>{running--;drain();});
      }
    }
    const clock=time=>new Date(time*1000).toLocaleTimeString('de-DE',{hour:'2-digit',minute:'2-digit'});
    async function preview(info,item,valid,signal){
      const backendId=options.backendId;
      try{
        let channelId=item.nativeChannelId;
        if(!nativeGuide(item)){
          if(item.nativeChannelId||typeof api.getChannels!=='function')return;
          channelIndex ||= indexChannels().catch(()=>null);
          channelId=(await channelIndex)?.get(guideKey(item.name));
        }
        if(!channelId||!valid()||signal.aborted)return;
        const fromTime=Math.floor(Date.now()/1000);
        if(!pending.has(channelId)){
          pending.set(channelId,api.getEpgNowNext({...clientOptions(options,guideOwner.signal),
            query:{backendId,channelId,fromTime,limit:2}}).finally(()=>pending.delete(channelId)));
        }
        const data=await pending.get(channelId);
        if(!valid()||signal.aborted)return;
        if(data.backendId!==backendId||data.channelId!==channelId||!Array.isArray(data.items))throw new Error();
        const events=data.items.map(e=>({...e,startTime:Number(e.startTime),endTime:Number(e.endTime)}))
          .filter(e=>e.channelId===channelId&&typeof e.title==='string'&&e.title.trim()&&
            Number.isSafeInteger(e.startTime)&&Number.isSafeInteger(e.endTime)&&
            e.endTime>e.startTime&&e.endTime>fromTime).sort((a,b)=>a.startTime-b.startTime);
        const live=events.find(e=>e.startTime<=fromTime);
        const next=events.find(e=>e.startTime>fromTime);
        info.replaceChildren();
        if(compact&&!nativeGuide(item))info.title="VDR-Programm nach Sendername";
        if(!live&&!next){
          if(nativeGuide(item))info.textContent='Noch keine Programmdaten vorhanden.';
          return;
        }
        if(!nativeGuide(item)&&!compact)info.appendChild(element(doc,'small','VDR-Programm nach Sendername'));
        if(live){
          info.appendChild(element(doc,'strong','Jetzt · '+live.title));
          const bar=element(doc,'progress');
          bar.max=live.endTime-live.startTime;
          bar.value=fromTime-live.startTime;
          bar.setAttribute('aria-label','Sendungsfortschritt '+clock(live.startTime)+' – '+clock(live.endTime));
          info.appendChild(bar);
          if(!compact)info.appendChild(element(doc,'small',clock(live.startTime)+' – '+clock(live.endTime)));
        }
        if(next&&!compact)info.appendChild(element(doc,'span','Danach · '+clock(next.startTime)+' · '+next.title));
        if(global.setTimeout&&Date.now()/1000<(live?live.endTime:next.startTime)){
          const boundary=live?live.endTime:next.startTime;
          const bar=live?info.querySelector?.('progress'):null;
          const tick=()=>{
            if(!valid()||signal.aborted)return;
            const now=Math.floor(Date.now()/1000);
            if(now>=boundary){
              info.replaceChildren();
              queue.push({valid,args:[info,item,valid,signal]});drain();
              return;
            }
            if(bar)bar.value=now-live.startTime;
            global.setTimeout(tick,Math.min(30,boundary-now)*1000);
          };
          tick();
        }
      }catch(_){if(valid()&&!signal.aborted&&nativeGuide(item))info.textContent='Programmdaten nicht verfügbar.';}
    }
    return {preview,enqueue,disposeGuide(){guideOwner.abort();queue.length=0;}};
  }
  // VOD is a view over the existing source catalog, not a second catalog,
  // playback owner or metadata cache. Only an explicit selection resolves
  // metadata; ordinary pages remain bounded local reads.
  function vodLibrary(doc,options,host) {
    const api=options.api,limit=24,episodeLimit=50;
    host.className='iptv-vod';host.hidden=true;
    const search=element(doc,'input');search.type='search';search.maxLength=256;
    search.placeholder='Titel suchen';search.setAttribute('aria-label','VOD-Titel suchen');
    const submitSearch=()=>{term=search.value||'';void loadPage(0);};
    const apply=button(doc,'Titel suchen',submitSearch);
    search.addEventListener('keydown',e=>{if(e.key==='Enter'){e.preventDefault();submitSearch();}});
    const controls=element(doc,'div');controls.className='iptv-vod-search';
    controls.appendChild(search);controls.appendChild(apply);
    const notice=element(doc,'p');notice.setAttribute('role','status');
    const grid=element(doc,'div');grid.className='iptv-vod-grid';
    const pageNav=element(doc,'div');pageNav.className='iptv-pagination';pageNav.hidden=true;
    const back=button(doc,'Vorherige Titel',()=>void loadPage(Math.max(0,offset-limit)));
    const count=element(doc,'span'),next=button(doc,'Weitere Titel',()=>{if(nextOffset!==null)void loadPage(nextOffset);});
    for(const node of [back,count,next])pageNav.appendChild(node);
    const detail=element(doc,'section');detail.className='iptv-vod-detail';detail.hidden=true;
    const history=element(doc,'section');history.className='iptv-vod-history';history.hidden=true;
    const historyList=element(doc,'div');historyList.className='iptv-vod-episodes';history.appendChild(element(doc,'h4','Weiterschauen'));history.appendChild(historyList);
    for(const node of [controls,notice,history,detail,grid,pageNav])host.appendChild(node);
    let active=false,mode='movie',source=null,scope='',term='',offset=0,nextOffset=null;
    let pageRequest=null,seriesRequest=null,episodeRequest=null,detailRun=null,episodeRun=null,historyRequest=null;
    let historyRows=[];
    let selectedCard=null,series=null,season=null,episodeOffset=0,episodeNext=null,readbackHierarchy=null;
    const validSource=s=>s&&/^[a-f0-9]{32}$/.test(s.sourceId)&&/^[a-f0-9]{32}$/.test(s.vodGeneration||'');
    const sourceKeyFor=s=>s?[s.sourceId,s.vodGeneration||'',String(s.vodCurrent)].join(':'):'';
    const query=(snapshot,params)=>({sourceId:snapshot.sourceId,generation:snapshot.vodGeneration,...params});
    const scoped=(data,snapshot)=>data&&data.sourceId===snapshot.sourceId&&data.generation===snapshot.vodGeneration&&Array.isArray(data.items);
    const itemValid=(item,type,snapshot)=>item&&typeof item.id==='string'&&
      item.id.length<=128&&item.id.startsWith('vod_'+snapshot.sourceId+'_'+type+'_')&&
      /^[A-Za-z0-9_]+$/.test(item.id)&&typeof item.title==='string'&&item.title.length>0;
    const previousNotice=()=>source&&!source.vodCurrent?'Bisheriger VOD-Katalog – Aktualisierung erforderlich. ':'';
    const cleanRequest=controller=>controller?.abort();
    const identity=(snapshot,item,type)=>'iptv-vod:'+snapshot.sourceId+':'+snapshot.vodGeneration+':'+type+':'+item.id;
    function validProgress(value){
      return value&&Number.isSafeInteger(value.positionSeconds)&&value.positionSeconds>=0&&
        Number.isSafeInteger(value.revision)&&value.revision>=0&&typeof value.completed==='boolean'&&
        (!value.completed||value.positionSeconds===0);
    }
    function progressTime(seconds){
      const h=Math.floor(seconds/3600),m=Math.floor(seconds/60)%60,n=seconds%60;
      return (h?h+':':'')+String(m).padStart(2,'0')+':'+String(n).padStart(2,'0');
    }
    function progressRequest(body,signal){
      const client=typeof api.requestJson==='function'?api:global.VdrSuiteClientApi;
      if(typeof client?.requestJson!=='function')return Promise.reject(new Error('progress_unavailable'));
      return Promise.resolve(client.requestJson('/api/v1/addons/iptv/playback-sessions',{
        method:'POST',headers:{'Content-Type':'application/json',...(options.mutationHeaders?.()||{})},
        body:JSON.stringify({resourceKind:'iptv-vod',backendId:options.backendId,...body}),
        cache:'no-store',credentials:'same-origin',signal
      }));
    }
    function renderHistory(){
      const snapshot=source;
      history.hidden=!active||!historyRows.length;
      historyList.replaceChildren(...historyRows.map(row=>button(doc,
        'Fortsetzen: '+row.title+' · '+progressTime(row.progress.positionSeconds),
        ()=>void options.playVod?.(snapshot,row,row.type))));
    }
    async function refreshHistory(){
      if(!active||!validSource(source)||!source.vodCurrent)return;
      cleanRequest(historyRequest);
      const snapshot=source,controller=new AbortController();historyRequest=controller;
      try{
        const data=await progressRequest({operation:'history',sourceId:snapshot.sourceId,generation:snapshot.vodGeneration},controller.signal);
        if(!active||historyRequest!==controller||controller.signal.aborted||source!==snapshot||!scoped(data,snapshot))return;
        historyRows=data.items.filter(row=>['movie','episode'].includes(row.type)&&
          itemValid(row,row.type==='movie'?'m':'e',snapshot)&&validProgress(row.progress)&&
          !row.progress.completed&&row.progress.positionSeconds>0).slice(0,50);
        renderHistory();
      }catch(error){
        if(!active||historyRequest!==controller||controller.signal.aborted)return;
        if([401,403].includes(error?.status)){historyRows=[];renderHistory();}
      }
    }
    function updateProgress(snapshot,item,type,progress){
      if(!active||sourceKeyFor(snapshot)!==scope||!validProgress(progress))return;
      for(const run of [detailRun,episodeRun])if(run?.itemId===item.id)run.updateProgress?.(progress);
      const old=historyRows.find(row=>row.id===item.id&&row.type===type);
      if(old&&old.progress.revision>progress.revision)return;
      if(!old&&(progress.completed||!progress.positionSeconds))return;
      if(old&&old.progress.revision===progress.revision)return;
      cleanRequest(historyRequest);historyRequest=null;
      historyRows=historyRows.filter(row=>row.id!==item.id||row.type!==type);
      if(!progress.completed&&progress.positionSeconds>0)
        historyRows.unshift({id:item.id,title:item.title,type,progress});
      historyRows=historyRows.slice(0,50);renderHistory();
    }

    function disposeImage(run) {
      if(!run)return;
      run.controller.abort();
      if(run.url){global.URL?.revokeObjectURL(run.url);run.url=null;}
    }
    function clearEpisode(){
      cleanRequest(episodeRequest);episodeRequest=null;disposeImage(episodeRun);episodeRun=null;
    }
    function clearDetail(restore=false){
      cleanRequest(seriesRequest);seriesRequest=null;clearEpisode();
      disposeImage(detailRun);detailRun=null;series=null;season=null;readbackHierarchy=null;
      detail.hidden=true;detail.replaceChildren();
      if(selectedCard){selectedCard.setAttribute('aria-pressed','false');if(restore)selectedCard.focus?.();}
      selectedCard=null;
    }
    function cancelPage(){
      cleanRequest(pageRequest);pageRequest=null;clearDetail();
    }
    function denied(error){
      if(![401,403,404].includes(error?.status))return false;
      reset(null);notice.textContent=message(error);options.onRevoked?.();return true;
    }
    function nav(busy){
      back.disabled=busy||offset===0;next.disabled=busy||nextOffset===null;
      pageNav.hidden=offset===0&&nextOffset===null;
    }
    function itemSubtitle(item) {
      return [item.year>0?String(item.year):'',item.category,item.language,item.quality,
        Number.isInteger(item.rating)&&item.rating>=0&&item.rating<=100?(item.rating/10).toFixed(1)+' / 10':''].filter(Boolean).join(' · ');
    }
    async function renderMetadata(run,item,parent) {
      if(typeof api.resolveIptvVodMetadata!=='function'||typeof api.getMetadataArtworkImage!=='function')return;
      // The central episode contract deliberately excludes season zero.
      // Keep native details and the series poster instead of fabricating coordinates.
      if(parent&&item.season<1)return;
      const signal=run.controller.signal;
      try{
        const result=await api.resolveIptvVodMetadata({backendId:options.backendId,item,
          ...(parent?{series:parent}:{}),headers:options.mutationHeaders?.()||{},signal});
        if(signal.aborted||!active)return;
        if(!result||result.status!=='matched')return;
        const candidate=parent?(result.episode||result.series):mode==='movie'?result.movie:result.series;
        if(!item.plot&&typeof candidate?.overview==='string'&&candidate.overview){
          run.plot.textContent=candidate.overview;run.plot.hidden=false;
        }
        const poster=candidate?.posterReference?candidate:parent?result.series:null;
        if(!poster?.posterReference||!global.Blob||!global.URL?.createObjectURL)return;
        const image=await api.getMetadataArtworkImage({backendId:options.backendId,candidate:poster,signal});
        if(signal.aborted||!active||!image||!['image/jpeg','image/png','image/webp'].includes(image.contentType))return;
        const url=global.URL.createObjectURL(new global.Blob([image.bytes],{type:image.contentType}));
        run.url=url;
        const img=element(doc,'img');img.alt='';img.decoding='async';img.src=url;
        img.addEventListener('error',()=>{
          if(run.url===url){global.URL.revokeObjectURL(url);run.url=null;run.poster.replaceChildren();run.poster.hidden=true;}
        },{once:true});
        run.poster.replaceChildren(img);run.poster.hidden=false;
      }catch(_){/* Optional metadata never blocks the original catalog. */}
    }
    function details(item,parent,target){
      const run={controller:new AbortController(),url:null,itemId:item.id,itemTitle:item.title,itemPlot:item.plot};
      const article=element(doc,'article');article.className='iptv-vod-description';
      run.poster=element(doc,'div');run.poster.className='iptv-vod-poster';run.poster.hidden=true;
      const body=element(doc,'div');body.className='iptv-vod-info';
      body.appendChild(element(doc,'h4',item.title));
      const subtitle=itemSubtitle(item);
      if(subtitle)body.appendChild(element(doc,'small',subtitle));
      run.plot=element(doc,'p',typeof item.plot==='string'?item.plot:'');run.plot.hidden=!item.plot;
      body.appendChild(run.plot);
      if((parent||mode==='movie')&&source?.vodCurrent&&typeof options.playVod==='function'){
        const snapshot=source,type=parent?'episode':'movie',resourceId=identity(snapshot,item,type);
        const label=element(doc,'small');label.hidden=true;
        const playButton=button(doc,'Abspielen',()=>void options.playVod(snapshot,item,type));
        const startOver=button(doc,'Von Anfang',()=>void options.playVod(snapshot,item,type,false));startOver.hidden=true;
        body.appendChild(label);body.appendChild(playButton);body.appendChild(startOver);
        run.updateProgress=progress=>{
          if(run.controller.signal.aborted||!validProgress(progress)||progress.revision<(run.progress?.revision||0))return;
          run.progress=progress;
          playButton.textContent=progress.completed?'Erneut abspielen':progress.positionSeconds>0?'Fortsetzen':'Abspielen';
          startOver.hidden=progress.completed||progress.positionSeconds===0;
          label.hidden=!progress.completed&&!progress.positionSeconds;
          label.textContent=progress.completed?'Gesehen':progress.positionSeconds>0?'Fortschritt: '+progressTime(progress.positionSeconds):'';
        };
        run.readProgress=async()=>{
          try{
            const data=await progressRequest({operation:'state',resourceId},run.controller.signal);
            if(!run.controller.signal.aborted&&active&&source===snapshot&&data?.resourceId===resourceId)run.updateProgress(data.progress);
          }catch(error){
            if([401,403].includes(error?.status)&&!run.controller.signal.aborted){
              run.progress=null;label.hidden=true;playButton.textContent='Abspielen';startOver.hidden=true;
            }
          }
        };
        void run.readProgress();
      }
      article.appendChild(run.poster);article.appendChild(body);
      target.appendChild(article);
      void renderMetadata(run,item,parent);
      return run;
    }
    function showItem(item,card){
      if(!active||!source)return;
      if(selectedCard===card&&!detail.hidden){detail.scrollIntoView?.({block:'nearest'});return;}
      clearDetail();selectedCard=card;card.setAttribute('aria-pressed','true');detail.hidden=false;
      detail.appendChild(button(doc,'Details schließen',()=>clearDetail(true)));
      detailRun=details(item,null,detail);
      if(mode==='series'){series=item;openHierarchy(item);}
      detail.scrollIntoView?.({block:'nearest'});
    }
    async function loadPage(at){
      cancelPage();if(!active)return;
      if(!validSource(source)){
        grid.replaceChildren();offset=0;nextOffset=null;nav(false);
        notice.textContent='Noch kein VOD-Katalog. Aktualisiere die Playlist in den IPTV-Einstellungen.';return;
      }
      const snapshot=source,controller=new AbortController();pageRequest=controller;
      notice.textContent=previousNotice()+'Lade Titel …';nav(true);
      try{
        const data=await api.getIptvChannels({...clientOptions(options,controller.signal),
          query:query(snapshot,{vod:mode,offset:at,limit,search:term})});
        if(!active||pageRequest!==controller||controller.signal.aborted||source!==snapshot)return;
        if(!scoped(data,snapshot)){notice.textContent='VOD-Katalog hat sich geändert. Bitte erneut suchen.';return;}
        const items=data.items.filter(item=>itemValid(item,mode==='movie'?'m':'s',snapshot));
        if(selectedCard)clearDetail();
        offset=at;nextOffset=Number.isSafeInteger(data.nextOffset)&&data.nextOffset>at?data.nextOffset:null;
        count.textContent=items.length?(offset+1)+'–'+(offset+items.length)+(Number.isSafeInteger(data.total)?' / '+data.total:''):'';
        grid.replaceChildren(...items.map(item=>{
          const card=button(doc,'',()=>showItem(item,card));card.className='iptv-vod-card';
          card.setAttribute('aria-pressed','false');
          card.appendChild(element(doc,'strong',item.title));
          const subtitle=itemSubtitle(item);if(subtitle)card.appendChild(element(doc,'small',subtitle));
          return card;
        }));
        notice.textContent=previousNotice()+(items.length?(Number.isSafeInteger(data.total)?data.total+' Titel':items.length+' Titel'):'Keine passenden Titel.');
      }catch(error){if(active&&pageRequest===controller&&!controller.signal.aborted&&!denied(error))notice.textContent=previousNotice()+message(error);}
      finally{if(active&&pageRequest===controller)nav(false);}
    }
    function openHierarchy(item){
      const snapshot=source,run=detailRun;
      const hierarchy=element(doc,'section');hierarchy.className='iptv-vod-hierarchy';
      const seasonPicker=element(doc,'select');seasonPicker.setAttribute('aria-label','Staffel');
      const seasonStatus=element(doc,'p');seasonStatus.setAttribute('role','status');
      const episodeStatus=element(doc,'p');episodeStatus.setAttribute('role','status');
      const episodes=element(doc,'div');episodes.className='iptv-vod-episodes';
      const episodeDetails=element(doc,'section');
      const episodeNav=element(doc,'div');episodeNav.className='iptv-pagination';episodeNav.hidden=true;
      const prevEpisode=button(doc,'Vorherige Folgen',()=>void loadEpisodes(Math.max(0,episodeOffset-episodeLimit)));
      const episodeCount=element(doc,'span');
      const nextEpisode=button(doc,'Weitere Folgen',()=>{if(episodeNext!==null)void loadEpisodes(episodeNext);});
      for(const node of [prevEpisode,episodeCount,nextEpisode])episodeNav.appendChild(node);
      const canExpand=!!snapshot.vodCurrent&&['xtream','xtream-live'].includes(snapshot.kind);
      const expand=button(doc,'Folgen aktualisieren',()=>void loadSeasons(true));expand.hidden=!canExpand;
      for(const node of [field(doc,'Staffel',seasonPicker),expand,seasonStatus,episodeStatus,episodes,episodeNav,episodeDetails])
        hierarchy.appendChild(node);
      detail.appendChild(hierarchy);
      const valid=()=>active&&source===snapshot&&series===item&&detailRun===run&&!run.controller.signal.aborted;
      let seasonsBusy=false,shownSeasons=[],episodeSignature='',shownEpisodes=[];
      function episodeNavigation(busy){
        prevEpisode.disabled=busy||episodeOffset===0;
        nextEpisode.disabled=busy||episodeNext===null;
        episodeNav.hidden=episodeOffset===0&&episodeNext===null;
      }
      function followingSeason(){return shownSeasons.find(number=>number>season);}
      function followingWithinPage(ep){
        return shownEpisodes.find(row=>row.episode>ep.episode);
      }
      function playFollowingSeason(){
        const nextSeason=followingSeason();
        if(nextSeason===undefined)return false;
        season=nextSeason;seasonPicker.value=String(season);
        episodeOffset=0;episodeNext=null;episodes.replaceChildren();
        void loadEpisodes(0,false,0);
        return true;
      }
      function updateFollowingButton(){
        if(!episodeRun?.followingButton)return;
        const ep=shownEpisodes.find(row=>row.id===episodeRun.itemId);
        episodeRun.followingButton.hidden=!ep||(!followingWithinPage(ep)&&
          episodeNext===null&&followingSeason()===undefined);
      }
      function selectEpisode(ep,play=false){
        if(!valid()||season!==ep.season||(!play&&episodeRun?.itemId===ep.id))return;
        disposeImage(episodeRun);episodeDetails.replaceChildren();
        episodeRun=details(ep,item,episodeDetails);
        if(snapshot.vodCurrent&&typeof options.playVod==='function'){
          const selectedRun=episodeRun;
          const following=button(doc,'Nächste Folge abspielen',()=>{
            if(!valid()||episodeRun!==selectedRun||!shownEpisodes.some(row=>row.id===ep.id))return;
            const candidate=followingWithinPage(ep);
            if(candidate){selectEpisode(candidate,true);return;}
            if(episodeNext!==null){void loadEpisodes(episodeNext,false,ep.episode);return;}
            playFollowingSeason();
          });
          episodeRun.followingButton=following;episodeDetails.appendChild(following);
          updateFollowingButton();
        }
        episodeDetails.scrollIntoView?.({block:'nearest'});
        if(play)void options.playVod(snapshot,ep,'episode');
      }
      async function loadEpisodes(at,keepDetail=false,afterEpisode=null){
        cleanRequest(episodeRequest);episodeRequest=null;
        if(!keepDetail){shownEpisodes=[];disposeImage(episodeRun);episodeRun=null;episodeDetails.replaceChildren();}
        const chosen=season;if(!valid()||chosen===null)return;
        const controller=new AbortController();episodeRequest=controller;
        const live=()=>valid()&&episodeRequest===controller&&!controller.signal.aborted&&season===chosen;
        episodeStatus.textContent='Lade Folgen …';episodeNavigation(true);
        try{
          const data=await api.getIptvChannels({...clientOptions(options,controller.signal),
            query:query(snapshot,{vod:'episode',seriesId:item.id,season:chosen,offset:at,limit:episodeLimit})});
          if(!live())return;
          if(!scoped(data,snapshot)){episodeStatus.textContent='Katalog hat sich geändert.';return;}
          const rows=data.items.filter(ep=>itemValid(ep,'e',snapshot)&&ep.seriesId===item.id&&ep.season===chosen&&Number.isInteger(ep.episode)&&ep.episode>0);
          if(episodeRun&&!rows.some(ep=>ep.id===episodeRun.itemId&&ep.title===episodeRun.itemTitle&&ep.plot===episodeRun.itemPlot)){
            disposeImage(episodeRun);episodeRun=null;episodeDetails.replaceChildren();
          }
          episodeOffset=at;episodeNext=Number.isSafeInteger(data.nextOffset)&&data.nextOffset>at?data.nextOffset:null;
          episodeCount.textContent=rows.length?(at+1)+'–'+(at+rows.length)+(Number.isSafeInteger(data.total)?' / '+data.total:''):'';
          const signature=JSON.stringify(rows);
          shownEpisodes=rows;
          if(!keepDetail||signature!==episodeSignature){
            episodes.replaceChildren(...rows.map(ep=>button(doc,'Folge '+ep.episode+' · '+ep.title,()=>selectEpisode(ep))));
            episodeSignature=signature;
          }
          updateFollowingButton();
          episodeStatus.textContent=rows.length?'':'Keine Folgen in dieser Staffel.';
          // Only an explicit Next action requests playback; ordinary browsing,
          // pagination, catalog/SSE refreshes and season selection never do.
          if(afterEpisode!==null){
            const candidate=rows.find(ep=>ep.episode>afterEpisode);
            if(candidate)selectEpisode(candidate,true);
            else if(episodeNext!==null)void loadEpisodes(episodeNext,false,afterEpisode);
            else if(!playFollowingSeason())episodeStatus.textContent='Keine weitere Folge verfügbar.';
          }
        }catch(error){if(live()&&!denied(error))episodeStatus.textContent=message(error);}
        finally{if(live())episodeNavigation(false);}
      }
      async function loadSeasons(fetchProvider,readback=false){
        if(!valid()||(fetchProvider&&!canExpand))return;
        cleanRequest(seriesRequest);const controller=new AbortController();seriesRequest=controller;
        const live=()=>valid()&&seriesRequest===controller&&!controller.signal.aborted;
        seasonsBusy=true;expand.disabled=true;seasonStatus.textContent=fetchProvider?'Aktualisiere Folgen …':'Lade Staffeln …';
        try{
          const data=await api.getIptvChannels({...clientOptions(options,controller.signal),
            query:query(snapshot,{vod:'seasons',seriesId:item.id,...(fetchProvider?{loadEpisodes:'1'}:{})})});
          if(!live())return;
          if(!scoped(data,snapshot)){seasonStatus.textContent='Katalog hat sich geändert.';return;}
          const seasonNumbers=[...new Set(data.items.filter(n=>Number.isSafeInteger(n)&&n>=0&&n<=9999))].sort((a,b)=>a-b);
          if(!seasonNumbers.length&&!fetchProvider&&!readback&&canExpand){void loadSeasons(true);return;}
          const previous=season;
          season=seasonNumbers.includes(previous)?previous:seasonNumbers[0]??null;
          if(seasonNumbers.join(',')!==shownSeasons.join(',')){
            seasonPicker.replaceChildren(...seasonNumbers.map(n=>option(doc,String(n),n===0?'Specials':'Staffel '+n)));
            shownSeasons=seasonNumbers;
          }
          seasonPicker.value=season===null?'':String(season);
          seasonStatus.textContent=data.episodeRefreshFailed?'Aktualisierung fehlgeschlagen – bisherige Folgen bleiben erhalten.':
            season===null?'Keine Staffeln verfügbar.':'';
          if(season!==null){
            if(readback&&previous===season)void loadEpisodes(episodeOffset,true);
            else{episodes.replaceChildren();episodeOffset=0;episodeNext=null;void loadEpisodes(0);}
          }
          else{clearEpisode();shownEpisodes=[];episodes.replaceChildren();episodeDetails.replaceChildren();episodeOffset=0;episodeNext=null;episodeNavigation(false);}
        }catch(error){if(live()&&!denied(error))seasonStatus.textContent=message(error)+' – bisherige Folgen bleiben erhalten.';}
        finally{if(live()){seasonsBusy=false;expand.disabled=false;}}
      }
      seasonPicker.addEventListener('change',()=>{
        if(!valid()||!/^\d+$/.test(seasonPicker.value))return;
        season=Number(seasonPicker.value);episodeOffset=0;episodeNext=null;episodes.replaceChildren();void loadEpisodes(0);
      });
      readbackHierarchy=()=>{if(valid()&&!seasonsBusy)void loadSeasons(false,true);};
      season=null;episodeOffset=0;episodeNext=null;void loadSeasons(false);
    }
    function reset(sourceValue){
      cancelPage();cleanRequest(historyRequest);historyRequest=null;historyRows=[];source=sourceValue;scope=sourceKeyFor(sourceValue);renderHistory();
      term='';search.value='';offset=0;nextOffset=null;grid.replaceChildren();count.textContent='';nav(false);
    }
    return {
      show(kind,sourceValue){
        if(active&&mode===kind&&scope===sourceKeyFor(sourceValue))return;
        active=true;host.hidden=false;mode=kind;reset(sourceValue);void loadPage(0);void refreshHistory();
      },
      sync(sourceValue,resync=false){
        if(!active)return;
        if(scope===sourceKeyFor(sourceValue)){
          if(resync){readbackHierarchy?.();void refreshHistory();}
          return;
        }
        reset(sourceValue);void loadPage(0);void refreshHistory();
      },
      refreshProgress(){if(active){void refreshHistory();void detailRun?.readProgress?.();void episodeRun?.readProgress?.();}},
      updateProgress,
      hide(){active=false;host.hidden=true;reset(null);},
      dispose(){active=false;reset(null);}
    };
  }
  function mount(parent,options) {
    let initial=options.initialFavorite;
    const doc=parent.ownerDocument,api=options.api;
    const root=element(doc,'section');root.className='module-placeholder iptv-browser';
    const vodOnly=options.section==='vod',liveOnly=options.section==='live';
    const heading=element(doc,'h3',vodOnly?'Online-Videothek':'IPTV'),status=element(doc,'p','Lade IPTV …');status.setAttribute('role','status');
    const source=element(doc,'select'),group=element(doc,'select'),search=element(doc,'input');
    search.type='search';search.maxLength=256;search.placeholder='Sender suchen';
    const groupsBack=button(doc,'Vorherige Gruppen',()=>loadGroups(groupPages[groupPages.length-2],-1));
    const channelsBack=button(doc,'Vorherige Sender',()=>loadChannels(channelPages[channelPages.length-2],-1));
    const groupsNext=button(doc,'Weitere Gruppen',()=>loadGroups(groupCursor,1));
    const channelsNext=button(doc,'Weitere Sender',()=>loadChannels(channelCursor,1));
    const apply=button(doc,'Suchen',()=>loadPages());
    const quality=element(doc,'select');
    quality.appendChild(option(doc,'auto','Automatisch'));
    quality.appendChild(option(doc,'720p','720p bevorzugen'));
    quality.appendChild(option(doc,'480p','480p bevorzugen'));
    quality.value='auto';
    const list=element(doc,'ul'),playerHost=element(doc,'div');
    const stopButton=button(doc,'Wiedergabe stoppen',()=>stopPlayback());
    const transport=element(doc,'div'),format=element(doc,'span');
    const previousButton=button(doc,'Vorheriger Sender',()=>step(-1));
    const nextButton=button(doc,'Nächster Sender',()=>step(1));
    const retry=button(doc,'Neu verbinden',()=>{if(active)void play(selected,active);});
    const alternativesButton=button(doc,'Alternative Streams',()=>{
      if(alternativeRun)resetAlternatives();
      else if(active&&selected)void startAlternatives(selected,active,playbackEpoch);
    });
    alternativesButton.setAttribute('aria-expanded','false');
    for(const node of [previousButton,nextButton,retry,alternativesButton,stopButton,format])transport.appendChild(node);
    const alternativesPanel=element(doc,'fieldset');alternativesPanel.hidden=true;
    alternativesPanel.appendChild(element(doc,'legend','Alternative Streams'));
    const alternativesNotice=element(doc,'p');alternativesNotice.setAttribute('role','status');
    const alternativesList=element(doc,'div');
    const alternativesMore=button(doc,'Weitere Treffer suchen',()=>{if(alternativeRun)void scanAlternatives(alternativeRun);});
    const alternativesAll=button(doc,'Alle Playlist-Einträge prüfen',()=>{
      const run=alternativeRun;
      if(!run||run.busy||!run.identity)return;
      run.fullScan=true;run.tasks=alternativeTasks(run,['']);
      void scanAlternatives(run);
    });
    alternativesPanel.appendChild(alternativesNotice);alternativesPanel.appendChild(alternativesList);
    alternativesPanel.appendChild(alternativesMore);alternativesPanel.appendChild(alternativesAll);

    transport.hidden=true;
    const toolbar=element(doc,'div'),pages=element(doc,'div');
    toolbar.className='iptv-toolbar';pages.className='iptv-groups';
    pages.appendChild(groupsBack);pages.appendChild(groupsNext);pages.hidden=true;
    const favoriteFilter=button(doc,'Favoriten',()=>{
      onlyRecent=false;onlyFavorites=!onlyFavorites;renderFavorites();resetChannels();void loadChannels(null);
    });
    const favoriteNotice=element(doc,'p');favoriteNotice.setAttribute('role','status');
    favoriteNotice.hidden=true;
    const liveControls=[field(doc,'Gruppe',group),field(doc,'Suche',search),apply,field(doc,'HLS-Qualität',quality),favoriteFilter,pages];
    toolbar.appendChild(field(doc,'Playlist',source));
    for(const node of liveControls)toolbar.appendChild(node);
    const modeControls=element(doc,'div');modeControls.className='iptv-views iptv-mode';
    const modeButtons=new Map();
    for(const [kind,label] of [['live','Live-TV'],['movie','Filme'],['series','Serien']]){
      if((vodOnly&&kind==='live')||(liveOnly&&kind!=='live'))continue;
      const control=button(doc,label,()=>switchMode(kind));
      control.setAttribute('aria-pressed',String(kind==='live'));modeButtons.set(kind,control);modeControls.appendChild(control);
    }
    modeControls.hidden=liveOnly;
    root.appendChild(heading);root.appendChild(modeControls);root.appendChild(status);root.appendChild(toolbar);
    const views=element(doc,'div');views.className='iptv-views';
    const layoutKey='vdr-suite.iptv.list.v1.'+options.backendId;
    let compact=false,onlyRecent=false,recent=[],showMatches=false;
    const histories=new Map();
    try{compact=global.localStorage.getItem(layoutKey)==='1';}catch(_){}
    function layout(){
      list.setAttribute('data-compact',String(compact));
      layoutButton.setAttribute('aria-pressed',String(compact));
    }
    const layoutButton=button(doc,'Listenansicht',()=>{
      compact=!compact;layout();
      try{global.localStorage.setItem(layoutKey,compact?'1':'0');}catch(_){}
    });
    const recentButton=button(doc,'Zuletzt gesehen',()=>{
      onlyFavorites=false;onlyRecent=!onlyRecent;renderFavorites();resetChannels();void loadChannels(null);
    });
    const clearHistory=button(doc,'Verlauf leeren',()=>{
      recent=[];histories.delete(storageKey);onlyRecent=false;
      renderFavorites();resetChannels();void loadChannels(null);
    });
    // Off by default: suggestions are requested only while this is pressed.
    const matchButton=button(doc,'Senderzuordnung',()=>{
      showMatches=!showMatches;matchButton.setAttribute('aria-pressed',String(showMatches));
      void showAssignments();
    });
    // Only an administrator receives the inventory; others see suggestions only.
    let writable=null;
    async function showAssignments(){
      writable=null;
      if(showMatches)try{
        const data=await api.getIptvSources(clientOptions(options));
        writable=new Map(data.sources.map(item=>[item.sourceId,item.revision]));
      }catch(_){}
      if(!current()||!selected)return;
      resetChannels();void loadChannels(null);
    }
    function assignment(selection,item){
      const host=element(doc,'div');host.className='iptv-match';
      host.appendChild(element(doc,'small',matchText(item.catalog)));
      const revision=writable&&writable.get(selection.sourceId);
      if(!revision)return host;
      async function save(input){
        try{
          await api.saveIptvSource({...clientOptions(options),headers:options.mutationHeaders?options.mutationHeaders():{}},
            {sourceId:selection.sourceId,expectedRevision:revision,name:'mapping',kind:'mapping',input,
              generation:selection.generation,entryId:item.entryId});
          if(!current())return;
          resetChannels();void loadChannels(null);
        }catch(error){if(current())status.textContent='Zuordnung nicht gespeichert. '+message(error);}
      }
      const target=c=>c.channelId+(c.feedId?'@'+c.feedId:'');
      const label=c=>c.name+(c.feedName?' · '+c.feedName:'')+' ('+c.channelId+')';
      if(item.catalog&&item.catalog.mapped){
        host.appendChild(button(doc,'Zuordnung aufheben',()=>save('-')));
      }else for(const c of item.catalog?item.catalog.candidates:[])
        host.appendChild(button(doc,'Übernehmen: '+label(c),()=>save(target(c))));
      const input=element(doc,'input'),results=element(doc,'div');
      input.maxLength=64;input.placeholder='Sendername im Katalog';input.setAttribute('aria-label','Sender suchen für '+item.name);
      host.appendChild(input);
      host.appendChild(button(doc,'Anderen Sender suchen',async()=>{
        const query=(input.value||'').trim();if(!query)return;
        try{
          const data=await api.getIptvChannels({...clientOptions(options),query:{sourceId:selection.sourceId,
            generation:selection.generation,limit:1,matches:'1',catalogQuery:query}});
          if(!current())return;
          results.replaceChildren(...(data.catalogResults||[]).map(c=>button(doc,'Zuordnen: '+label(c),()=>save(target(c)))));
          if(!results.children.length)results.appendChild(element(doc,'small','Kein Sender gefunden.'));
        }catch(error){if(current())status.textContent=message(error);}
      }));
      host.appendChild(results);
      return host;
    }
    // Catalog metadata is not a playlist. It offers discovery only; the
    // existing playlist and explicit MediaSession selection remain authoritative.
    const catalogPanel=element(doc,'fieldset');catalogPanel.hidden=true;
    const catalogInput=element(doc,'input');catalogInput.type='search';catalogInput.maxLength=64;
    const catalogCountry=element(doc,'select'),catalogLanguage=element(doc,'select'),catalogCategory=element(doc,'select');
    const catalogNotice=element(doc,'p');catalogNotice.setAttribute('role','status');
    const catalogList=element(doc,'ul');
    let catalogRequest=0,catalogAbort=null,catalogOffset=0,catalogNextOffset=null,catalogApplied={};
    const catalogButton=button(doc,'Senderkatalog',()=>{
      catalogPanel.hidden=!catalogPanel.hidden;
      catalogButton.setAttribute('aria-expanded',String(!catalogPanel.hidden));
      if(catalogPanel.hidden)resetCatalog();
      else applyCatalog();
    });
    function catalogLabel(code,type){
      if(type==='category')return groupLabel(code);
      try{return new Intl.DisplayNames(['de'],{type}).of(type==='region'&&code==='UK'?'GB':code)||code;}
      catch(_){return code;}
    }
    function fillCatalogSelect(select,codes,type){
      const choices=Array.isArray(codes)?codes.filter(code=>typeof code==='string'):[];
      const saved=select.value||'';
      if(saved&&!choices.includes(saved))choices.push(saved);
      const optionsList=choices.map(code=>({code,label:catalogLabel(code,type)}))
        .sort((a,b)=>a.label.localeCompare(b.label,'de'));
      select.replaceChildren(option(doc,'','Alle'),...optionsList.map(x=>option(doc,x.code,x.label)));
      select.value=choices.includes(saved)?saved:'';
    }
    function resetCatalog(){
      ++catalogRequest;catalogAbort?.abort();catalogAbort=null;
      catalogList.replaceChildren();catalogNotice.textContent='';catalogNextOffset=null;
      catalogBack.disabled=catalogNext.disabled=true;
    }
    function applyCatalog(){
      catalogApplied={};
      const term=(catalogInput.value||'').trim();
      if(term)catalogApplied.catalogQuery=term;
      for(const [key,input] of [['catalogCountry',catalogCountry],['catalogLanguage',catalogLanguage],['catalogCategory',catalogCategory]])
        if(input.value)catalogApplied[key]=input.value;
      void browseCatalog(0);
    }
    const catalogBack=button(doc,'Vorherige Katalogseite',()=>void browseCatalog(Math.max(0,catalogOffset-20)));
    const catalogNext=button(doc,'Weitere Katalogsender',()=>{if(catalogNextOffset!==null)void browseCatalog(catalogNextOffset);});
    const catalogApply=button(doc,'Katalog durchsuchen',applyCatalog);
    async function browseCatalog(offset){
      resetCatalog();
      if(!current()||catalogPanel.hidden)return;
      if(!selected||!selected.generation){catalogNotice.textContent='Noch keine importierte Playlist.';return;}
      const selection=selected,request=catalogRequest;
      catalogAbort=new AbortController();
      catalogNotice.textContent='Lade Senderkatalog …';
      try{
        const data=await api.getIptvChannels({...clientOptions(options,catalogAbort.signal),query:{
          sourceId:selection.sourceId,generation:selection.generation,catalogBrowse:'1',catalogOffset:offset,...catalogApplied}});
        if(!current()||catalogPanel.hidden||request!==catalogRequest||selected!==selection)return;
        if(data.sourceId!==selection.sourceId||data.generation!==selection.generation)return;
        if(data.catalogState!=='ready'){
          catalogNotice.textContent=({disabled:'Senderkatalog ist in den IPTV-Einstellungen ausgeschaltet.',
            loading:'Senderkatalog wird im Hintergrund geladen.',unavailable:'Senderkatalog derzeit nicht erreichbar.'})[data.catalogState]||'Senderkatalog nicht verfügbar.';
          return;
        }
        const facets=data.catalogFacets||{};
        fillCatalogSelect(catalogCountry,facets.countries,'region');
        fillCatalogSelect(catalogLanguage,facets.languages,'language');
        fillCatalogSelect(catalogCategory,facets.categories,'category');
        const items=Array.isArray(data.catalogResults)?data.catalogResults:[];
        catalogList.replaceChildren(...items.map(item=>{
          const row=element(doc,'li');row.appendChild(element(doc,'span',item.name));
          const details=[item.country?catalogLabel(item.country,'region'):'',
            ...(item.languages||[]).map(code=>catalogLabel(code,'language')),
            ...(item.categories||[]).map(code=>catalogLabel(code,'category'))].filter(Boolean);
          if(details.length)row.appendChild(element(doc,'small',' · '+details.join(' · ')));
          return row;
        }));
        catalogOffset=offset;
        catalogNextOffset=Number.isSafeInteger(data.catalogNextOffset)&&data.catalogNextOffset>offset?data.catalogNextOffset:null;
        catalogBack.disabled=offset===0;catalogNext.disabled=catalogNextOffset===null;
        catalogNotice.textContent=items.length?'Katalogsender '+(offset+1)+'–'+(offset+items.length)+' · nur Senderinformationen':'Keine Katalogsender gefunden.';
      }catch(error){if(current()&&request===catalogRequest&&!catalogPanel.hidden)catalogNotice.textContent=message(error);}
    }
    catalogButton.setAttribute('aria-expanded','false');
    catalogPanel.appendChild(element(doc,'legend','Senderkatalog (IPTV-org)'));
    for(const [label,input,type] of [['Land',catalogCountry,'region'],['Sprache',catalogLanguage,'language'],['Kategorie',catalogCategory,'category']]){
      fillCatalogSelect(input,[],type);catalogPanel.appendChild(field(doc,label,input));
      input.addEventListener('change',applyCatalog);
    }
    for(const node of [field(doc,'Sendername',catalogInput),catalogApply,catalogNotice,catalogList,catalogBack,catalogNext])catalogPanel.appendChild(node);
    catalogInput.addEventListener('keydown',event=>{if(event.key==='Enter'){event.preventDefault();applyCatalog();}});
    catalogBack.disabled=catalogNext.disabled=true;
    matchButton.setAttribute('aria-pressed','false');
    for(const node of [layoutButton,recentButton,clearHistory,matchButton,catalogButton])views.appendChild(node);
    layout();root.appendChild(views);root.appendChild(catalogPanel);
    root.appendChild(favoriteNotice);
    const badges=new WeakMap();
    const observer=typeof global.IntersectionObserver==='function'?new global.IntersectionObserver(entries=>{
      for(const entry of entries)if(entry.isIntersecting&&entry.target.isConnected){
        observer.unobserve(entry.target);badges.get(entry.target)?.();
      }
    },{rootMargin:'120px'}):null;
    let saved=new Set(),onlyFavorites=false,storageKey='',total=null;
    const memory=new Map();
    function restoreFavorites(selection){
      const key=selection?'vdr-suite.iptv.favorites.v1.'+options.backendId+'.'+selection.sourceId:'';
      if(key!==storageKey){recent=histories.get(key)||[];onlyRecent=false;onlyFavorites=false;favoriteNotice.hidden=true;}
      storageKey=key;
      saved=memory.get(key)||new Set();
      if(key&&!memory.has(key)){
        saved=new Set(storedIds(key));
        memory.set(key,saved);
      }
      renderFavorites();
    }
    function renderFavorites(){
      recentButton.textContent='Zuletzt gesehen ('+recent.length+')';
      recentButton.disabled=!recent.length;
      recentButton.title='Nur während dieser IPTV-Ansicht und je Playlist';
      recentButton.setAttribute('aria-pressed',String(onlyRecent));
      clearHistory.hidden=!onlyRecent;
      if(!saved.size)onlyFavorites=false;
      favoriteFilter.textContent='Favoriten ('+saved.size+')';
      favoriteFilter.title='Nur Favoriten dieses Browsers anzeigen';
      favoriteFilter.disabled=!saved.size;
      favoriteFilter.setAttribute('aria-pressed',String(onlyFavorites));
    }
    function saveFavorites(){
        try{global.localStorage.setItem(storageKey,JSON.stringify([...saved]));}
        catch(_){
          favoriteNotice.textContent='Browserspeicher nicht verfügbar. Favoriten gelten nur für diese Ansicht.';
          favoriteNotice.hidden=false;
        }
    }
    function reorder(row,item,items,index,valid){
      const moves=element(doc,'div');moves.className='iptv-moves';
      for(const delta of [-1,1]){
        const peer=items[index+delta];
        const move=button(doc,delta<0?'↑':'↓',async()=>{
          if(!valid()||reading||!onlyFavorites||!peer)return;
          const order=[...saved],a=order.indexOf(item.entryId),b=order.indexOf(peer.entryId);
          if(a<0||b<0)return;
          [order[a],order[b]]=[order[b],order[a]];
          saved=new Set(order);memory.set(storageKey,saved);saveFavorites();
          const selection=selected;
          await loadChannels(null);
          if(current()&&selected===selection&&onlyFavorites)
            visible.find(x=>x.item.entryId===item.entryId)?.node.focus?.();
        });
        move.disabled=!peer;
        move.setAttribute('aria-label',item.name+(delta<0?' nach oben':' nach unten'));
        moves.appendChild(move);
      }
      row.appendChild(moves);
    }
    function favorite(row,item,selection){
      const star=button(doc,'',()=>{
        if(!current()||selection!==selected)return;
        const refresh=onlyFavorites;
        favoriteNotice.hidden=true;
        if(saved.has(item.entryId))saved.delete(item.entryId);
        else if(saved.size<100)saved.add(item.entryId);
        else{
          favoriteNotice.textContent='Bis zu 100 Favoriten pro Playlist. Entferne zuerst einen Stern.';
          favoriteNotice.hidden=false;return;
        }
        saveFavorites();
        paint();renderFavorites();
        if(refresh){resetChannels();void loadChannels(null);}
      });
      function paint(){
        const marked=saved.has(item.entryId);
        star.textContent=marked?'★':'☆';
        star.setAttribute('aria-label','Favorit · '+item.name);
        star.setAttribute('aria-pressed',String(marked));
      }
      star.className='iptv-star';paint();row.appendChild(star);
    }
    transport.className='iptv-controls';list.className='iptv-stations';
    playerHost.className='iptv-player';
    renderFavorites();
    const pagination=element(doc,'div'),counter=element(doc,'span');
    pagination.className='iptv-pagination';
    for(const node of [channelsBack,counter,channelsNext])pagination.appendChild(node);
    const vodHost=element(doc,'section'),vod=vodLibrary(doc,{...options,playVod},vodHost);
    for(const node of [playerHost,transport,alternativesPanel,list,pagination,vodHost])root.appendChild(node);
    parent.replaceChildren(root);
    let viewMode='live',liveDirty=false;
    function switchMode(kind){
      if(kind===viewMode)return;
      viewMode=kind;for(const [value,control] of modeButtons)control.setAttribute('aria-pressed',String(value===kind));
      const live=kind==='live';status.hidden=!live;
      for(const node of liveControls)node.hidden=!live;
      views.hidden=list.hidden=!live;
      pages.hidden=!live||(groupsBack.disabled&&groupsNext.disabled);
      if(live){
        vod.hide();navigation();
        if(liveDirty){liveDirty=false;loadPages();}
      }else{
        resetCatalog();catalogPanel.hidden=true;catalogButton.setAttribute('aria-expanded','false');favoriteNotice.hidden=true;navigation();
        vod.show(kind,selected);
      }
    }
    let disposed=false,libraryEpoch=0,pageEpoch=0,groupEpoch=0,channelEpoch=0,libraryAbort=null,pageAbort=null;
    let sources=[],selected=null,filter=null,query='',groupCursor=null,channelCursor=null;
    const current=()=>!disposed&&root.isConnected!==false;
    let audioState=null;
    let playerGuide=null,playback=null,playbackEpoch=0,closing=Promise.resolve();
    let groupPages=[],channelPages=[],visible=[],active=null,reading=false,alternativeRun=null;
    function adjacent(direction){
      const index=visible.findIndex(row=>active&&row.item.entryId===active.entryId);
      return visible[index<0?(direction>0?0:visible.length-1):index+direction];
    }
    const failed=new Set();
    function navigation(){
      const finite=!!playback&&!active;
      previousButton.hidden=nextButton.hidden=retry.hidden=alternativesButton.hidden=finite;
      pagination.hidden=viewMode!=='live'||(channelPages.length<2&&channelCursor===null);
      channelsBack.disabled=reading||channelPages.length<2;
      channelsNext.disabled=reading||channelCursor===null;
      previousButton.disabled=(!active&&!!playback)||reading||(!adjacent(-1)&&channelsBack.disabled);
      nextButton.disabled=(!active&&!!playback)||reading||(!adjacent(1)&&channelsNext.disabled);
      for(const row of visible){
        const unavailable=failed.has(row.item.entryId);
        row.node.setAttribute('data-failed',String(unavailable));
        row.node.title=unavailable?'Letzter Start fehlgeschlagen':'';
        row.node.setAttribute('aria-current',!unavailable&&active&&row.item.entryId===active.entryId?'true':'false');
      }
    }
    function step(direction){
      if(!active||reading)return;
      const target=adjacent(direction);
      if(target)void play(selected,target.item);
      else if(direction>0&&channelCursor!==null)void loadChannels(channelCursor,1,true);
      else if(direction<0&&channelPages.length>1)void loadChannels(channelPages[channelPages.length-2],-1,true);
    }
    function stopPlayback() {
      resetAlternatives();
      playerGuide?.abort();playerGuide=null;
      ++playbackEpoch;
      const old=playback;playback=null;playerHost.replaceChildren();transport.hidden=true;active=null;format.textContent='';navigation();
      if(old)closing=Promise.resolve(old.destroy()).catch(()=>null);
      return closing;
    }
    function playable(selection,item) {
      return !!selection.catalogCurrent && ['live','unknown'].includes(item.kind) &&
        /^[0-9a-f]{32}$/.test(selection.sourceId) && /^[0-9a-f]{32}$/.test(selection.generation) &&
        /^iptv_[0-9a-f]{32}$/.test(item.entryId) &&
        global.VdrSuiteLivePlayback && typeof global.VdrSuiteLivePlayback.createLivePanel==='function';
    }
    function resetAlternatives(){
      alternativeRun?.controller.abort();alternativeRun=null;
      alternativesPanel.hidden=true;alternativesButton.setAttribute('aria-expanded','false');
      alternativesNotice.textContent='';alternativesList.replaceChildren();
      alternativesMore.hidden=alternativesAll.hidden=true;
    }
    const validAlternative=run=>current()&&alternativeRun===run&&!run.controller.signal.aborted&&
      run.epoch===playbackEpoch&&selected===run.source&&active?.entryId===run.item.entryId;
    function currentPlaylist(selection){
      return sources.find(s=>s.sourceId===selection.sourceId&&s.generation===selection.generation&&s.catalogCurrent);
    }
    async function exactAlternativeEntry(run,selection,id){
      if(!currentPlaylist(selection)||!/^iptv_[0-9a-f]{32}$/.test(id))return null;
      const data=await api.getIptvChannels({...clientOptions(options,run.controller.signal),query:{
        sourceId:selection.sourceId,generation:selection.generation,entries:id.slice(5),limit:1,matches:'1'}});
      if(!validAlternative(run)||!currentPlaylist(selection)||data.sourceId!==selection.sourceId||
         data.generation!==selection.generation||!Array.isArray(data.items))return null;
      const items=data.items.filter(item=>item.entryId===id&&playable(selection,item));
      return items.length===1?items[0]:null;
    }
    function alternativeTasks(run,terms){
      // Try the current playlist first, then the other authorized current
      // playlists; each round handles at most one page per search task.
      const candidates=run.identity?[run.source,...sources.filter(s=>s.sourceId!==run.source.sourceId)]:[run.source];
      return terms.flatMap(term=>candidates.filter(s=>currentPlaylist(s)).map(selection=>({selection,term,after:null})));
    }
    function equivalentAlternative(run,item){
      const identity=catalogIdentity(item);
      return run.identity?identity?.key===run.identity.key:
        !!run.fallbackKey&&stationKey(item.name)===run.fallbackKey;
    }
    function drawAlternatives(run){
      if(!validAlternative(run))return;
      alternativesList.replaceChildren(...[...run.found.values()].map(({selection,item})=>{
        const choice=button(doc,(run.identity?'Alternative starten · ':'Ähnlichen Sender starten · ')+item.name+
          ' · '+selection.name,()=>void chooseAlternative(run,selection,item));
        choice.disabled=run.busy;return choice;
      }));
      alternativesMore.hidden=!run.tasks.length;
      alternativesMore.disabled=run.busy;
      alternativesAll.hidden=!run.identity||run.fullScan||!!run.tasks.length;
      alternativesAll.disabled=run.busy;
      if(run.busy)return;
      const count=run.found.size;
      const summary=run.identity?(count?count+' passend zugeordnete Streams.':'Keine passend zugeordneten Streams gefunden.'):
        'Nur Namensähnlichkeit – Senderidentität nicht bestätigt.'+(count?'':' Keine ähnlichen Sender gefunden.');
      alternativesNotice.textContent=summary+(run.tasks.length?' Weitere Playlist-Seiten können geprüft werden.':'')+
        (run.incomplete?' Einige Playlist-Seiten waren nicht verfügbar.':'');
    }
    async function scanAlternatives(run){
      if(!validAlternative(run)||run.busy)return;
      run.busy=true;alternativesNotice.textContent='Suche in vorhandenen Playlists …';drawAlternatives(run);
      try{
        // A click checks at most four pages of 50 rows; no hidden full scan,
        // direct stream-provider fetch, background retry or playlist modification.
        for(let i=0;i<4&&run.tasks.length&&validAlternative(run);++i){
          const task=run.tasks.shift(),selection=task.selection;
          if(!currentPlaylist(selection))continue;
          try{
            const data=await api.getIptvChannels({...clientOptions(options,run.controller.signal),query:{
              sourceId:selection.sourceId,generation:selection.generation,matches:'1',limit:50,
              ...(task.term?{search:task.term}:{}),...(task.after!==null?{after:task.after}:{})}});
            if(!validAlternative(run))return;
            if(data.sourceId!==selection.sourceId||data.generation!==selection.generation||
               !currentPlaylist(selection)||!Array.isArray(data.items)){run.incomplete=true;continue;}
            for(const item of data.items){
              if(selection.sourceId===run.source.sourceId&&item.entryId===run.item.entryId)continue;
              if(!playable(selection,item)||!equivalentAlternative(run,item))continue;
              run.found.set(selection.sourceId+':'+item.entryId,{selection,item});
            }
            if(Number.isSafeInteger(data.nextAfter)&&data.nextAfter>=0&&
               (task.after===null||data.nextAfter>task.after)&&data.items.length)
              run.tasks.push({...task,after:data.nextAfter});
          }catch(_){if(!validAlternative(run))return;run.incomplete=true;}
        }
      }finally{if(validAlternative(run)){run.busy=false;drawAlternatives(run);}}
    }
    async function startAlternatives(selection,item,epoch){
      resetAlternatives();
      const run={source:selection,item,epoch,controller:new AbortController(),identity:null,fallbackKey:'',
        found:new Map(),tasks:[],busy:true,fullScan:false,incomplete:false};
      alternativeRun=run;
      alternativesPanel.hidden=false;alternativesButton.setAttribute('aria-expanded','true');
      alternativesNotice.textContent='Senderzuordnung wird geprüft …';
      try{
        const anchor=await exactAlternativeEntry(run,selection,item.entryId);
        if(!validAlternative(run))return;
        if(!anchor){alternativesNotice.textContent='Sender nicht mehr in der aktuellen Playlist verfügbar.';return;}
        run.identity=catalogIdentity(anchor);run.fallbackKey=stationKey(anchor.name);
        // Keep the older same-playlist name search as an explicitly
        // unconfirmed recovery aid if no reliable identity is available.
        if(!run.identity&&!run.fallbackKey){alternativesNotice.textContent='Keine eindeutige Senderzuordnung.';return;}
        const terms=[...new Set([run.fallbackKey,run.identity?stationKey(run.identity.name):'']
          .filter(Boolean).map(term=>Array.from(term).slice(0,64).join('')))];
        if(!terms.length){terms.push('');run.fullScan=true;}
        run.tasks=alternativeTasks(run,terms);
        run.busy=false;
        await scanAlternatives(run);
      }catch(error){if(validAlternative(run))alternativesNotice.textContent=message(error);}
      finally{if(validAlternative(run))run.busy=false;}
    }
    async function chooseAlternative(run,selection,item){
      if(!validAlternative(run)||run.busy)return;
      run.busy=true;alternativesNotice.textContent='Alternative wird geprüft …';drawAlternatives(run);
      try{
        // Re-read both visible authorized entries before disturbing playback.
        // The existing MediaSession still owns final admission.
        const anchor=await exactAlternativeEntry(run,run.source,run.item.entryId);
        const candidate=anchor?await exactAlternativeEntry(run,selection,item.entryId):null;
        if(!validAlternative(run))return;
        if(!anchor||!candidate||!equivalentAlternative(run,anchor)||!equivalentAlternative(run,candidate)||
           (!run.identity&&catalogIdentity(anchor))){
          run.found.delete(selection.sourceId+':'+item.entryId);
          alternativesNotice.textContent='Zuordnung oder Playlist geändert. Bitte erneut suchen.';
          return;
        }
        const target=currentPlaylist(selection);
        if(!target)return;
        if(target!==selected){
          initial=null;failed.clear();selected=target;source.value=target.sourceId;restoreFavorites(target);
          filter=null;loadPages();if(!catalogPanel.hidden)void browseCatalog(0);
          if(viewMode!=='live')vod.sync(target);
        }
        void play(target,candidate);
      }catch(error){if(validAlternative(run))alternativesNotice.textContent=message(error);}
      finally{
        if(validAlternative(run)){
          run.busy=false;
          const note=alternativesNotice.textContent;
          drawAlternatives(run);alternativesNotice.textContent=note;
        }
      }
    }
    function offerAlternatives(selection,item,epoch,detail){
      if(!current()||epoch!==playbackEpoch||!selected||selected.sourceId!==selection.sourceId||
         selected.generation!==selection.generation||active?.entryId!==item.entryId||failed.has(item.entryId))return;
      const audio=playerHost.querySelector?.('.iptv-audio');
      if(audio)audio.hidden=true;
      failed.add(item.entryId);navigation();format.textContent='';
      if(!alternativeRun&&!/catalog_changed|unauthorized|forbidden/i.test(detail))
        void startAlternatives(selected,item,epoch);
    }
    async function playVod(selection,item,type,resume=true) {
      const valid=()=>current()&&selected&&selected.sourceId===selection.sourceId&&
        selected.vodGeneration===selection.vodGeneration&&selected.vodCurrent;
      if(!valid()||typeof global.VdrSuiteLivePlayback?.createVodPanel!=='function')return;
      const stopped=stopPlayback(),epoch=playbackEpoch;
      await stopped;
      if(!valid()||epoch!==playbackEpoch)return;
      const id='iptv-vod:'+selection.sourceId+':'+selection.vodGeneration+':'+type+':'+item.id;
      try{
        playback=global.VdrSuiteLivePlayback.createVodPanel({id,title:item.title,resume,onProgress:progress=>{if(current())vod.updateProgress(selection,item,type,progress);}},options.backendId);
      }catch(_){playerHost.replaceChildren(element(doc,'p','VOD-Player nicht verfügbar.'));return;}
      playerHost.replaceChildren(playback.element);transport.hidden=false;navigation();
      playerHost.scrollIntoView?.({block:'nearest'});
      try{await playback.start();}
      catch(_){if(current()&&epoch===playbackEpoch)playerHost.replaceChildren(element(doc,'p','VOD-Start fehlgeschlagen.'));}
    }
    async function play(selection,item) {
      if(!current()||selected!==selection||!playable(selection,item))return;
      const stopped=stopPlayback(),epoch=playbackEpoch;
      await stopped;
      if(!current()||epoch!==playbackEpoch||selected!==selection)return;
      const id='iptv:'+selection.sourceId+':'+selection.generation+':'+item.entryId;
      try{
        playback=global.VdrSuiteLivePlayback.createLivePanel({channelId:id,name:item.name},options.backendId,{iptv:true,hlsQuality:quality.value,
          onIptvFailure:detail=>void offerAlternatives(selection,item,epoch,detail)});
      }catch(_){
        status.textContent='Player konnte nicht geöffnet werden. Bitte Sender erneut auswählen.';
        return;
      }
      playerHost.replaceChildren(playback.element);transport.hidden=false;active=item;failed.delete(item.entryId);navigation();
      const video=playback.element.querySelector&&playback.element.querySelector('video');
      if(video){
        const key=storageKey;let counted=false;
        listen(video,'playing',()=>{
          if(counted||!current()||epoch!==playbackEpoch||key!==storageKey||failed.has(item.entryId))return;
          counted=true;
          recent=[item.entryId,...recent.filter(id=>id!==item.entryId)].slice(0,20);
          histories.set(key,recent);renderFavorites();
        });
        const describe=()=>{
          if(current()&&epoch===playbackEpoch)format.textContent=video.videoWidth&&video.videoHeight?
            ' · '+video.videoWidth+' × '+video.videoHeight:'';
        };
        for(const event of ['loadedmetadata','resize','emptied'])listen(video,event,describe);
        describe();
        if(audioState){
          video.volume=audioState.volume;
          video.muted=audioState.muted;
        }
        const controls=element(doc,'div');controls.className='iptv-audio';
        const volume=element(doc,'input');
        volume.type='range';volume.min='0';volume.max='100';volume.step='1';
        volume.setAttribute('aria-label','Lautstärke');
        const mute=button(doc,'Ton aus',()=>{
          if(!video.volume){video.volume=0.5;video.muted=false;}
          else video.muted=!video.muted;
        });
        const syncVolume=()=>{
          if(!current()||epoch!==playbackEpoch)return;
          if(Number.isFinite(video.volume))audioState={volume:video.volume,muted:video.muted};
          volume.value=String(Math.round(video.volume*100));
          mute.textContent=video.muted||video.volume===0?'Ton an':'Ton aus';
        };
        listen(volume,'input',()=>{
          video.volume=Number(volume.value)/100;
          video.muted=video.volume===0;
        });
        listen(video,'volumechange',syncVolume);syncVolume();
        controls.appendChild(mute);controls.appendChild(volume);
        if(video.requestFullscreen||video.webkitEnterFullscreen){
          controls.appendChild(button(doc,'Vollbild',async()=>{
            try{
              if(video.requestFullscreen)await video.requestFullscreen();
              else video.webkitEnterFullscreen();
            }catch(_){if(current()&&epoch===playbackEpoch)format.textContent='Vollbild nicht verfügbar.';}
          }));
        }
        playerHost.appendChild(controls);
      }
      if(typeof playerHost.scrollIntoView==='function')playerHost.scrollIntoView({block:'nearest'});
      if(typeof api.getEpgNowNext==='function'){
        const info=element(doc,'div');info.className='iptv-guide';playerHost.appendChild(info);
        playerGuide=new AbortController();
        void preview(info,item,()=>current()&&epoch===playbackEpoch,playerGuide.signal);
      }
      try{await playback.start();}
      catch(_){if(current()&&epoch===playbackEpoch)status.textContent='Start fehlgeschlagen. Bitte neu verbinden.';}
    }
    function clearPages() {
      ++pageEpoch;++groupEpoch;if(pageAbort)pageAbort.abort();pageAbort=new AbortController();
      group.replaceChildren(option(doc,'all','Alle Gruppen'));group.value='all';
      groupPages=[];pages.hidden=true;groupsBack.disabled=groupsNext.disabled=true;groupCursor=null;
      resetChannels();
    }
    function resetChannels(){
      counter.textContent='';total=null;observer?.disconnect();++channelEpoch;visible=[];reading=false;channelCursor=null;channelPages=[];list.replaceChildren();navigation();
    }
    function pageQuery() {return {sourceId:selected.sourceId,generation:selected.generation,search:query,limit:50,
      ...(showMatches?{matches:'1'}:{})};}
    function pageHistory(pages,after,direction){
      if(direction<0)pages.pop();
      else if(direction>0)pages.push(after);
      else return [null];
      return pages;
    }
    async function loadGroups(after,direction=0) {
      if(!current()||!selected||!selected.generation)return;
      const epoch=pageEpoch,request=++groupEpoch,selection=selected;groupsBack.disabled=groupsNext.disabled=true;
      try {
        const data=await api.getIptvGroups({...clientOptions(options,pageAbort.signal),query:{...pageQuery(),...(after!==null?{after}:{})}});
        if(!current()||epoch!==pageEpoch||request!==groupEpoch||selected!==selection)return;
        if(data.sourceId!==selection.sourceId||data.generation!==selection.generation)return;
        if(direction>0&&!data.items.length){groupCursor=null;return;}
        groupPages=pageHistory(groupPages,after,direction);
        const choices=[option(doc,'all','Alle Gruppen')];
        if(filter!==null&&!data.items.some(item=>item.name===filter))choices.push(option(doc,'g:'+filter,groupLabel(filter)));
        for(const item of data.items)choices.push(option(doc,'g:'+item.name,groupLabel(item.name)+' ('+item.count+')'));
        group.replaceChildren(...choices);group.value=filter===null?'all':'g:'+filter;
        groupCursor=data.nextAfter;
      } catch(error) {if(current()&&epoch===pageEpoch&&request===groupEpoch)status.textContent=message(error);}
      finally{if(current()&&request===groupEpoch){groupsBack.disabled=groupPages.length<2;groupsNext.disabled=groupCursor===null;pages.hidden=viewMode!=='live'||(groupsBack.disabled&&groupsNext.disabled);}}
    }
    function timerInterval(timer) {
      if(timer.weekdays&&timer.weekdays!=='-------')return null;
      const start=String(timer.startTime),end=String(timer.endTime);
      if(/^\d{10}$/.test(start)&&/^\d{10}$/.test(end)&&Number(start)<Number(end))
        return [Number(start),Number(end)];
      if(!/^\d{4}-\d{2}-\d{2}$/.test(timer.day)||!/^\d{1,4}$/.test(start)||!/^\d{1,4}$/.test(end))return null;
      const [year,month,day]=timer.day.split('-').map(Number);
      function clock(value,offset){
        const hour=Math.floor(Number(value)/100),minute=Number(value)%100;
        const date=new Date(year,month-1,day+offset,hour,minute);
        if(date.getHours()!==hour||date.getMinutes()!==minute||
           (!offset&&(date.getDate()!==day||date.getMonth()!==month-1))||
           new Date(date.getTime()+3600000).getHours()===hour)return NaN;
        return date.getTime()/1000;
      }
      const a=clock(start,0),b=clock(end,Number(end)<Number(start)?1:0);
      return a<b?[a,b]:null;
    }
    function timerSummary(data,event){
      if(!data||(data.backendId&&data.backendId!==options.backendId)||data.meta?.partial||data.page?.hasMore)
        throw new Error();
      const timers=Array.isArray(data)?data:(data.timers||data.items);
      if(!Array.isArray(timers))throw new Error();
      const changes=[];
      let unknown=0,recording=false,scheduled=false;
      for(const timer of timers){
        if(!timer||(timer.backendId&&timer.backendId!==options.backendId))throw new Error();
        const id=timer.channelId;
        if(typeof id!=='string'||!id.startsWith('I-'))continue;
        const running=timer.recording===true||Boolean(Number(timer.flags)&8);
        if(!running&&!(timer.enabled??timer.active??(Number(timer.flags)&1)))continue;
        const range=timerInterval(timer);
        if(!range){++unknown;continue;}
        const from=Math.max(event.startTime,range[0]),to=Math.min(event.endTime,range[1]);
        if(from>=to)continue;
        if(id===event.channelId){
          if(event.eventId&&String(timer.eventId)===event.eventId){
            scheduled=true;recording=recording||running;
          }
          continue;
        }
        changes.push([from,1,id],[to,-1,id]);
      }
      // Half-open intervals. Multiple timers on one channel share a stream.
      changes.sort((a,b)=>a[0]-b[0]||a[1]-b[1]);
      const active=new Map();
      let peak=1;
      for(const [,delta,id] of changes){
        const count=(active.get(id)||0)+delta;
        if(count)active.set(id,count);else active.delete(id);
        peak=Math.max(peak,1+active.size);
      }
      return (recording?'VDR nimmt diese Sendung auf. ':scheduled?'Aktiver Timer vorhanden. ':'')+
        'Mit dieser Sendung bis zu '+peak+' IPTV-Sender gleichzeitig (Einzeltimer, Ortszeit des Browsers). '+
        (unknown?unknown+' Timer nicht auswertbar. ':'')+'Freie Tuner und Anbieterlimit unbekannt.';
    }
    function addTimerCheck(host,event,current){
      if(typeof api.getLiveNativeTimers!=='function'||typeof api.getNativeTimerConflicts!=='function')return;
      const result=element(doc,'p');result.setAttribute('role','status');
      const check=button(doc,'Aufnahmestatus und Konflikte prüfen',async()=>{
        if(!current()||check.disabled)return;
        check.disabled=true;result.textContent='VDR wird abgefragt …';
        const opts=clientOptions(options,pageAbort.signal);
        try{
          const [timers,conflicts]=await Promise.allSettled([api.getLiveNativeTimers(opts),api.getNativeTimerConflicts(opts)]);
          if(!current())return;
          let summary='Timerdaten nicht verfügbar.';
          try{summary=timerSummary(timers.value,event);}catch(_){}
          const report=conflicts.value;
          const reliable=report&&report.available===true&&!report.checkAdvised&&
            (!report.backendId||report.backendId===options.backendId)&&!report.meta?.partial&&
            Array.isArray(report.conflicts)&&report.count===report.conflicts.length&&
            (report.total===undefined||report.total===report.count);
          const status=reliable?'VDR meldet insgesamt '+report.count+(report.count===1?' Konflikt':' Konflikte')+' für bestehende Timer.':
            'Konfliktbericht nicht verfügbar oder unvollständig.';
          result.textContent=summary+' '+status;
        }catch(_){if(current())result.textContent='Prüfung nicht verfügbar.';}
        finally{check.disabled=false;}
      });
      host.appendChild(check);host.appendChild(result);
    }
    function addProgramme(row,item,valid) {
      if(typeof api.getEpgWindow!=='function'||typeof options.programmeDetail!=='function')return;
      const backendId=options.backendId,channelId=item.nativeChannelId;
      const box=element(doc,'section'),notice=element(doc,'p'),events=element(doc,'div'),detail=element(doc,'div');
      notice.setAttribute('role','status');
      box.hidden=true;
      let serial=0,selection=0;
      const toggle=button(doc,'Aufnahme planen',async()=>{
        if(!valid())return;
        const request=++serial;
        box.hidden=!box.hidden;
        toggle.setAttribute('aria-expanded',String(!box.hidden));
        toggle.textContent=box.hidden?'Aufnahme planen':'Programm schließen';
        events.replaceChildren();detail.replaceChildren();
        if(box.hidden)return;
        const live=()=>valid()&&request===serial;
        const fromTime=Math.floor(Date.now()/1000),untilTime=fromTime+12*3600;
        notice.textContent='Lade Programm …';
        try{
          const data=await api.getEpgWindow({...clientOptions(options,pageAbort.signal),
            query:{backendId,channelId,fromTime,untilTime,limit:192}});
          if(!live())return;
          if(data.backendId!==backendId||data.channelId!==channelId||data.meta?.partial!==false||
             !Array.isArray(data.items)||data.items.length>192)throw new Error();
          const entries=[];
          for(const event of data.items){
            const start=Number(event.startTime),end=Number(event.endTime);
            if(event.channelId!==channelId||typeof event.title!=='string'||!event.title.trim()||
              !Number.isSafeInteger(start)||!Number.isSafeInteger(end)||start<=0||end<=start||
              start>=untilTime||end<=fromTime)continue;
            // Only project the API's native ID. Never substitute a cache key or provider ID.
            const eventId=typeof event.eventId==='string'&&/^[A-Za-z0-9._:-]{1,160}$/.test(event.eventId)?
              event.eventId:'';
            const programme={channelId,eventId,title:event.title,subtitle:typeof event.subtitle==='string'?event.subtitle:'',
              startTime:start,endTime:end,durationSeconds:end-start};
            const time=new Date(start*1000).toLocaleString('de-DE',{weekday:'short',hour:'2-digit',minute:'2-digit'});
            entries.push(button(doc,time+' · '+event.title,async()=>{
              if(!live())return;
              const chosen=++selection;
              const current=()=>live()&&chosen===selection;
              detail.replaceChildren();
              if(end<=Date.now()/1000){notice.textContent='Sendung beendet. Programm erneut öffnen.';return;}
              try{
                const card=await options.programmeDetail(programme,{channelId,name:item.name},backendId,current);
                if(current()&&card){
                  detail.replaceChildren(card);
                  addTimerCheck(detail,programme,current);
                }
              }catch(_){if(current())notice.textContent='Sendungsdetails nicht verfügbar.';}
            }));
          }
          notice.textContent=entries.length?(data.page?.hasMore?'Programmausschnitt · erste 192 Einträge':'Nächste 12 Stunden'):'Keine Sendungen im EPG.';
          events.replaceChildren(...entries);
        }catch(_){if(live())notice.textContent='Programm nicht verfügbar.';}
      });
      toggle.setAttribute('aria-expanded','false');
      box.appendChild(notice);box.appendChild(detail);box.appendChild(events);
      if(options.openModule)for(const [name,label] of [['timers','Timer und Konflikte'],['searchtimers','Suchtimer'],['recordings2','Aufnahmen']])
        box.appendChild(button(doc,label,()=>{if(valid())options.openModule(name);}));
      row.appendChild(toggle);row.appendChild(box);
    }
    const {preview,enqueue,disposeGuide}=guidePreview(options,doc,current);
    function addGuide(row,item,valid) {
      if(typeof api.getEpgNowNext!=='function'||!['live','unknown'].includes(item.kind))return;
      const info=element(doc,'div');info.className='iptv-guide';
      const load=()=>enqueue(info,item,valid,pageAbort.signal);
      if(observer){badges.set(row,load);observer.observe(row);}
      else load();
      row.appendChild(info);
      if(nativeGuide(item))addProgramme(row,item,valid);
    }
    async function loadChannels(after,direction=0,tune=false) {
      if(!current()||!selected||!selected.generation)return;
      const epoch=pageEpoch,request=++channelEpoch,selection=selected,tuneEpoch=playbackEpoch;reading=true;navigation();
      try {
        const valid=()=>current()&&epoch===pageEpoch&&request===channelEpoch&&selected===selection;
        const params={...pageQuery(),...(filter!==null?{group:filter}:{})};
        const data=onlyFavorites||onlyRecent?
          await orderedStations(options,params,onlyFavorites?[...saved]:recent,pageAbort.signal,valid):
          await api.getIptvChannels({...clientOptions(options,pageAbort.signal),
            query:{...params,...(after!==null?{after}:{})}});
        if(!valid()||!data)return;
        if(data.sourceId!==selection.sourceId||data.generation!==selection.generation)return;
        if(direction>0&&!data.items.length){channelCursor=null;status.textContent='Ende der Senderliste.';return;}
        if(after===null)total=Number.isSafeInteger(data.total)&&data.total>=0?data.total:null;
        channelPages=pageHistory(channelPages,after,direction);
        observer?.disconnect();visible=[];
        list.replaceChildren(...data.items.map((item,index)=>{
          const row=element(doc,'li');
          const title=item.name.replace(/(?:\s*(?:\(\d+p\)|\[Geo-blocked\]|\[Not 24\/7\]))+$/i,'').trim();
          const details=[];
          const qualityTag=item.name.match(/\((\d+p)\)/i);
          if(qualityTag)details.push(qualityTag[1]);
          if(/\[Geo-blocked\]/i.test(item.name))details.push('Regional beschränkt');
          if(/\[Not 24\/7\]/i.test(item.name))details.push('Zeitweise verfügbar');
          const badge=element(doc,'div');badge.className='iptv-badge';
          badge.setAttribute('aria-hidden','true');
          badge.textContent=title.slice(0,2).toUpperCase();
          if(typeof global.createChannelLogoElement==='function'){
            const load=()=>badge.replaceChildren(global.createChannelLogoElement(title,item.nativeChannelId||'',true,item.logoUrl));
            if(observer){badges.set(badge,load);observer.observe(badge);}
            else load();
          }
          row.appendChild(badge);
          const playableHere=playable(selection,item);
          if(playableHere){
            const node=button(doc,title||item.name,()=>void play(selection,item));
            node.className="iptv-tune";visible.push({item,node});row.appendChild(node);
          }else row.appendChild(element(doc,'span',title||item.name));
          if(playableHere)favorite(row,item,selection);
          const meta=element(doc,'small');meta.className='iptv-meta';
          if(item.group&&item.group.toLowerCase()!=='undefined')meta.appendChild(element(doc,'span',groupLabel(item.group)));
          for(const tag of details)meta.appendChild(element(doc,'span',tag));
          if(meta.children.length)row.appendChild(meta);
          if(showMatches&&(item.catalog||writable))row.appendChild(assignment(selection,item));
          if(onlyFavorites&&data.items.length>1)reorder(row,item,data.items,index,valid);
          addGuide(row,item,valid);
          return row;
        }));
        counter.textContent=data.items.length?channelPages.length+(total===null?'':' / '+(onlyFavorites?1:Math.ceil(total/50))):'';
        channelCursor=total!==null&&channelPages.length*50>=total?null:data.nextAfter;
        const catalogNote=data.catalogState==='disabled'?'Senderkatalog ist ausgeschaltet (Add-on-Einstellungen). ':
          data.catalogState==='loading'?'Senderkatalog wird geladen … ':
          data.catalogState==='unavailable'?'Senderkatalog derzeit nicht erreichbar. ':'';
        status.textContent=catalogNote+(selection.catalogCurrent?'':'Bisheriger Katalog – Aktualisierung erforderlich. ')+
          (data.items.length?'Seite '+channelPages.length+(total===null?' · '+data.items.length:' von '+(onlyFavorites?1:Math.ceil(total/50))+' · '+total)+' Sender':
          onlyRecent?'Keine passenden zuletzt gesehenen Sender.':onlyFavorites?'Keine passenden Favoriten. Suche und Gruppe prüfen.':'Keine Sender auf dieser Seite');
        if(initial){
          const target=visible.find(row=>row.item.entryId===initial.entryId);
          initial=null;
          if(target&&tuneEpoch===playbackEpoch)void play(selection,target.item);
        }
        if(tune&&tuneEpoch===playbackEpoch&&active){
          if(visible.length)void play(selection,visible[direction>0?0:visible.length-1].item);
          else status.textContent='Keine abspielbaren Live-Sender auf dieser Seite. Bitte weiterblättern.';
        }
      } catch(error) {if(current()&&epoch===pageEpoch&&request===channelEpoch)status.textContent=message(error);}
      finally{if(current()&&request===channelEpoch){reading=false;navigation();}}
    }
    function loadPages() {
      clearPages();query=search.value||'';
      if(!selected||!selected.generation){status.textContent='Noch kein importierter Katalog.';return;}
      void loadGroups(null);void loadChannels(null);
    }
    async function reload(resync=false) {
      if(!current())return;resetAlternatives();const epoch=++libraryEpoch;if(libraryAbort)libraryAbort.abort();libraryAbort=new AbortController();
      try {
        const data=await api.getIptvLibrary(clientOptions(options,libraryAbort.signal));
        if(!current()||epoch!==libraryEpoch||data.backendId!==options.backendId)return;
        if(!data.enabled){histories.clear();restoreFavorites(null);void stopPlayback();clearPages();source.replaceChildren();sources=[];selected=null;resetCatalog();vod.sync(null);status.hidden=false;status.textContent='IPTV ist deaktiviert.';if(options.onRevoked)options.onRevoked();return;}
        if(alternativeRun)resetAlternatives();
        status.hidden=viewMode!=='live';
        const previous=selected;sources=data.sources;selected=sources.find(item=>initial&&item.sourceId===initial.sourceId)||sources.find(item=>previous&&item.sourceId===previous.sourceId)||sources[0]||null;
        restoreFavorites(selected);
        if(initial&&selected&&selected.generation===initial.generation&&selected.sourceId===initial.sourceId&&saved.has(initial.entryId))onlyFavorites=true;
        else initial=null;
        renderFavorites();
        if(previous?.generation!==selected?.generation||previous?.sourceId!==selected?.sourceId)failed.clear();
        if(!previous||!selected||previous.sourceId!==selected.sourceId)filter=null;
        if(!selected||previous&&previous.sourceId!==selected.sourceId||active&&
          (!selected.catalogCurrent||previous?.generation!==selected.generation)||playback&&!active&&!selected.vodCurrent)void stopPlayback();
        source.replaceChildren(...sources.map(item=>option(doc,item.sourceId,item.name)));source.value=selected?selected.sourceId:'';
        if(viewMode==='live'){loadPages();if(!catalogPanel.hidden)void browseCatalog(0);}
        else{
          if(previous?.sourceId!==selected?.sourceId||previous?.generation!==selected?.generation||reading){
            clearPages();liveDirty=true;
          }
          vod.sync(selected,resync===true);
        }
      } catch(error) {if(current()&&epoch===libraryEpoch){resetAlternatives();resetCatalog();clearPages();liveDirty=true;status.hidden=false;status.textContent=message(error);if([401,403,404].includes(error.status)){histories.clear();restoreFavorites(null);void stopPlayback();source.replaceChildren();sources=[];selected=null;vod.sync(null);if(options.onRevoked)options.onRevoked();}}}
    }
    source.addEventListener('change',()=>{initial=null;failed.clear();void stopPlayback();selected=sources.find(item=>item.sourceId===source.value)||null;restoreFavorites(selected);filter=null;
      if(viewMode==='live'){loadPages();if(!catalogPanel.hidden)void browseCatalog(0);}
      else{clearPages();liveDirty=true;vod.sync(selected);}
    });
    group.addEventListener('change',()=>{filter=group.value==='all'?null:group.value.slice(2);resetChannels();void loadChannels(null);});
    search.addEventListener('keydown',event=>{if(event.key==='Enter'){event.preventDefault();loadPages();}});
    const stream=options.createSource?options.createSource():null;
    listen(stream,'update',event=>{try{const data=JSON.parse(event.data);if(data.backendId===options.backendId){if(data.changedDomains.includes('iptv'))void reload();if(data.changedDomains.includes('continueWatching'))vod.refreshProgress();}}catch(_){}});
    listen(stream,'resync',()=>void reload(true));
    if(vodOnly){switchMode('movie');status.hidden=false;}
    void reload();
    return {dispose(){disposed=true;vod.dispose();resetCatalog();disposeGuide();++libraryEpoch;void stopPlayback();clearPages();if(libraryAbort)libraryAbort.abort();close(stream);parent.replaceChildren();},reload};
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
    if(!source||!['xtream','xtream-live'].includes(source.kind))return '';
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
  function renderSelection(doc,host,data,submit) {
    const categories={sp:'Sport',ne:'Nachrichten',fi:'Filme',se:'Serien',do:'Dokumentationen',sh:'Shopping',
      ad:'Erwachsene',ki:'Kinder',mu:'Musik',ot:'Weitere Kategorien'};
    const labels=['Sprachen','Länder','Kategorien'];
    const fallback={de:'Deutsch',en:'Englisch',fr:'Französisch',it:'Italienisch',es:'Spanisch',tr:'Türkisch',
      DE:'Deutschland',AT:'Österreich',CH:'Schweiz',GB:'Großbritannien',US:'USA'};
    const names=['language','region'].map(type=>{
      try{return new Intl.DisplayNames(['de'],{type});}catch(_){return null;}
    });
    function label(i,key){
      if(i===2)return categories[key]||key;
      if(key==='xx'||key==='ZZ')return 'Nicht zugeordnet';
      return names[i]?names[i].of(key):(fallback[key]||key);
    }
    const selected=data.choices.split('|').map(s=>s==='*'?null:new Set(s==='-'?[]:s.split(',')));
    const original=new Map(data.items.map(row=>[row.group,row.correction]));
    const corrections=new Map(original);
    const total=data.items.reduce((n,row)=>n+row.count,0);
    const preview=element(doc,'strong');preview.setAttribute('role','status');
    const boxes=labels.map((title,i)=>{
      const section=element(doc,'details');section.open=i===0;
      const titleNode=element(doc,'summary',title),body=element(doc,'div');
      section.appendChild(titleNode);section.appendChild(body);
      return {section,body,titleNode};
    });
    const manual=element(doc,'details'),group=element(doc,'select'),language=element(doc,'select');
    manual.appendChild(element(doc,'summary','Sprache einer Gruppe korrigieren'));
    for(const key of [...original.keys()].sort())group.appendChild(option(doc,key,key||'Ohne Gruppe'));
    const available=new Set('de en fr it es tr pl nl pt ru ar uk el ro sv no da fi cs hu ja zh hi xx'.split(' '));
    for(const row of data.items){
      for(const key of row.tag.slice(5,-1).split(':'))available.add(key);
      if(row.correction)available.add(row.correction);
    }
    language.appendChild(option(doc,'','Automatisch erkennen'));
    for(const key of [...available].sort((a,b)=>label(0,a).localeCompare(label(0,b),'de')))
      language.appendChild(option(doc,key,label(0,key)));
    group.value=group.children[0]?group.children[0].value:'';
    const sync=()=>{language.value=corrections.get(group.value)||'';};
    group.addEventListener('change',sync);sync();
    language.addEventListener('change',()=>{corrections.set(group.value,language.value);draw();});
    manual.appendChild(field(doc,'Anbietergruppe',group));manual.appendChild(field(doc,'Sprache der Gruppe',language));
    const save=button(doc,'Auswahl speichern',()=>{
      const changes=[...corrections].filter(([key,value])=>original.get(key)!==value);
      const choices=selected.map(set=>set===null?'*':[...set].sort().join(',')||'-').join('|');
      void submit(choices,changes);
    });
    const rows=data.items.map(row=>({group:row.group,count:row.count,
      values:[row.tag.slice(5,-1).split(':'),[row.tag.slice(0,2)],[row.tag.slice(2,4)]]}));
    const values=(row,i)=>i===0&&corrections.get(row.group)?[corrections.get(row.group)]:row.values[i];
    function update(){
      let count=0;
      for(const row of rows)if(selected.every((set,i)=>!set||values(row,i).some(key=>set.has(key))))count+=row.count;
      preview.textContent=count+' von '+total+' Sendern ausgewählt';
      save.disabled=count===0;
      boxes.forEach(({titleNode},i)=>{titleNode.textContent=labels[i]+(selected[i]?' ('+selected[i].size+' ausgewählt)':' (alle)');});
    }
    function draw(){
      boxes.forEach(({body},i)=>{
        const counts=new Map();
        for(const row of rows)for(const key of values(row,i))counts.set(key,(counts.get(key)||0)+row.count);
        if(selected[i])for(const key of selected[i])if(!counts.has(key))counts.set(key,0);
        body.replaceChildren(button(doc,'Alle',()=>{selected[i]=null;draw();}),
          button(doc,'Keine',()=>{selected[i]=new Set();draw();}));
        const keys=[...counts.keys()].sort((a,b)=>counts.get(b)-counts.get(a)||a.localeCompare(b));
        for(const key of keys){
          const check=element(doc,'input');check.type='checkbox';check.value=key;
          check.checked=selected[i]===null||selected[i].has(key);
          check.addEventListener('change',()=>{
            if(selected[i]===null)selected[i]=new Set(keys);
            if(check.checked)selected[i].add(key);else selected[i].delete(key);
            update();
          });
          const line=element(doc,'div');line.appendChild(field(doc,label(i,key)+' ('+counts.get(key)+')',check));body.appendChild(line);
        }
      });
      update();
    }
    host.replaceChildren(element(doc,'p','Sprachen sind Schätzungen aus Playlist, Senderkennung und Namen. Die Tonspur wird nicht geprüft. Mehrsprachige Sender zählen nur einmal.'),
      ...boxes.map(b=>b.section),manual,preview,save);
    draw();
  }
  // Read-only planning. A matching name is never a binding to a VDR channel.
  function importPreview(doc,options,current,append) {
    const host=element(doc,'details'),area=element(doc,'fieldset');
    host.appendChild(element(doc,'summary','VDR-Import vorbereiten'));host.appendChild(area);
    const search=element(doc,'input'),list=element(doc,'div'),report=element(doc,'div');
    search.type='search';search.maxLength=256;
    const status=element(doc,'p',''),count=element(doc,'p',''),basket=element(doc,'ul');
    status.setAttribute('role','status');
    const find=button(doc,'Sender anzeigen',()=>load(null));
    const more=button(doc,'Weitere Kandidaten',()=>load(after));
    const mark=button(doc,'Seite auswählen',()=>{for(const row of page)if(chosen.size<100)chosen.set(row.item.entryId,row.item);status.textContent='';refresh();});
    const clear=button(doc,'Auswahl leeren',()=>{chosen.clear();status.textContent='';refresh();});
    const compare=button(doc,'Mit VDR abgleichen',()=>check());
    const chosen=new Map();
    let selectionVersion=null,source=null,page=[],after=null,term='',request=null,previous=null;
    for(const node of [element(doc,'p','Der Abgleich ist schreibgeschützt. Einzelne Live-Sender können danach ausdrücklich an die VDR-Liste angehängt werden.'),
      field(doc,'Sender oder Gruppe',search),find,status,list,more,mark,clear,count,basket,compare,report])area.appendChild(node);
    const key=name=>name.normalize('NFKC').trim().replace(/\s+/g,' ').toLowerCase();
    function cancel(){
      if(request)request.abort();
      request=null;
    }
    function refresh(){
      report.replaceChildren();
      for(const row of page){
        row.check.checked=chosen.has(row.item.entryId);
        row.check.disabled=!row.check.checked&&chosen.size>=100;
      }
      basket.replaceChildren(...Array.from(chosen.values(),item=>{
        const li=element(doc,'li');
        li.appendChild(button(doc,'Entfernen: '+item.name+(item.group?' · '+groupLabel(item.group):''),()=>{
          chosen.delete(item.entryId);status.textContent='';refresh();
        }));
        return li;
      }));
      count.textContent=chosen.size+' von maximal 100 Sendern ausgewählt';
      mark.disabled=!page.length||chosen.size>=100;
      clear.disabled=compare.disabled=!chosen.size;
      more.disabled=after===null;
    }
    function choose(row,on){
      if(on&&chosen.size<100)chosen.set(row.item.entryId,row.item);
      if(!on)chosen.delete(row.item.entryId);
      status.textContent='';refresh();
    }
    function reset(item,version){
      cancel();source=item;selectionVersion=version;chosen.clear();previous=null;page=[];after=null;
      host.open=false;host.hidden=!item||!item.catalogCurrent||!item.generation||typeof options.api.getChannels!=='function';
      search.value=term='';status.textContent='';list.replaceChildren();area.disabled=false;refresh();
    }
    async function run(work){
      if(!current()||host.hidden||request)return;
      const owner=new AbortController();request=owner;area.disabled=true;
      const valid=()=>current()&&request===owner;
      try{await work(clientOptions(options,owner.signal),valid);}
      catch(error){
        if(valid()){
          report.replaceChildren();
          if([401,403,404,409].includes(error.status)){chosen.clear();page=[];after=null;previous=null;list.replaceChildren();refresh();}
          status.textContent=error.status===409?'Katalog geändert. Bitte Quellen neu laden.':
            error.status===403?'Keine Leseberechtigung für diesen Abgleich.':'Abgleich unvollständig. Bitte erneut versuchen.';
        }
      }finally{if(valid()){request=null;area.disabled=false;}}
    }
    function load(cursor){
      return run(async(opts,valid)=>{
        const query=cursor===null?search.value.trim():term;
        status.textContent='Sender werden geladen …';
        const data=await options.api.getIptvChannels({...opts,query:{sourceId:source.sourceId,
          generation:source.generation,search:query,limit:50,...(cursor===null?{}:{after:cursor})}});
        if(!valid())return;
        if(data.sourceId!==source.sourceId||data.generation!==source.generation)throw {status:409};
        if(!Array.isArray(data.items)||data.items.length>50||(data.nextAfter!==null&&
          (!Number.isSafeInteger(data.nextAfter)||data.nextAfter<0||(cursor!==null&&data.nextAfter<=cursor))))throw new Error();
        term=query;after=data.nextAfter;page=[];
        for(const item of data.items){
          if(!['live','unknown'].includes(item.kind)||!/^iptv_[0-9a-f]{32}$/.test(item.entryId)||!key(item.name))continue;
          const check=element(doc,'input');check.type='checkbox';
          const row={item,check};page.push(row);
          check.addEventListener('change',()=>choose(row,check.checked));
        }
        list.replaceChildren(...page.map(({item,check})=>{
          const line=element(doc,'div');
          line.appendChild(field(doc,item.name+(item.group?' · '+groupLabel(item.group):'')+(item.kind==='unknown'?' (Typ nicht angegeben)':''),check));
          return line;
        }));
        status.textContent=page.length+' Kandidaten auf dieser Seite';
        refresh();
      });
    }
    function check(){
      return run(async(opts,valid)=>{
        report.replaceChildren();status.textContent='VDR-Sender werden abgeglichen …';
        const native=new Map(),names=new Map(),cursors=new Set();
        let cursor;
        for(;;){
          const data=await options.api.getChannels({...opts,query:{backendIds:[options.backendId],limit:100,
            sort:'backendId,channelNumber,channelId',order:'asc',cursor}});
          if(!valid())return;
          if(!data.meta||data.meta.partial!==false||
             (data.meta.sources&&(!Array.isArray(data.meta.sources)||data.meta.sources.length!==1||
               data.meta.sources[0].backendId!==options.backendId||data.meta.sources[0].state!=='ok'))||!data.page||typeof data.page.hasMore!=='boolean'||
             !Array.isArray(data.items)||data.items.length>100)throw new Error();
          for(const row of data.items){
            if(row.backendId!==options.backendId||typeof row.channelId!=='string'||!row.channelId||
               native.has(row.channelId)||typeof row.name!=='string'||!Number.isSafeInteger(row.channelNumber))throw new Error();
            native.set(row.channelId,row);
            const label=key(row.name);
            if(!names.has(label))names.set(label,[]);
            names.get(label).push(row);
          }
          if(!data.page.hasMore)break;
          cursor=data.page.nextCursor;
          if(!data.items.length||typeof cursor!=='string'||!cursor||cursors.has(cursor)||cursors.size>=499)throw new Error();
          cursors.add(cursor);
        }
        const snapshot=await options.api.getIptvSources({...opts,query:{sourceId:source.sourceId,generation:source.generation}});
        if(!valid())return;
        if(snapshot.sourceId!==source.sourceId||snapshot.generation!==source.generation||snapshot.version!==selectionVersion)
          throw {status:409};
        const library=await options.api.getIptvLibrary(opts);
        if(!valid())return;
        if(!library.enabled||library.backendId!==options.backendId||!library.sources.some(s=>
          s.sourceId===source.sourceId&&s.generation===source.generation&&s.catalogCurrent))throw {status:409};
        const frequencies=new Map();
        for(const item of chosen.values())frequencies.set(key(item.name),(frequencies.get(key(item.name))||0)+1);
        let conflicts=0;
        const results=element(doc,'ul');
        for(const item of chosen.values()){
          const label=key(item.name),matches=names.get(label)||[],notes=[];
          if(item.kind==='unknown')notes.push('Live-Typ prüfen');
          if(frequencies.get(label)>1)notes.push('Name mehrfach ausgewählt');
          if(matches.length)notes.push('Namensgleich in VDR: '+matches.slice(0,5).map(m=>'Nr. '+m.channelNumber+' '+m.name).join(', ')+
            (matches.length>5?' und '+(matches.length-5)+' weitere':''));
          if(notes.length)++conflicts;
          const line=element(doc,'li',item.name+(item.group?' · '+groupLabel(item.group):'')+' — '+(notes.join(' · ')||'Kein gleicher Name in VDR'));
          if(!notes.length&&typeof options.api.importIptvChannel==='function'){
            const candidate=source,version=selectionVersion;
            line.appendChild(button(doc,'An VDR anhängen: '+item.name,()=>{
              if(candidate===source&&chosen.has(item.entryId)&&current())void append(candidate,item,version);
            }));
          }
          results.appendChild(line);
        }
        if(previous){
          let added=0,removed=0,changed=0;
          for(const [id,row] of native){
            const old=previous.get(id);
            if(!old)++added;
            else if(old.name!==row.name||old.channelNumber!==row.channelNumber)++changed;
          }
          for(const id of previous.keys())if(!native.has(id))++removed;
          report.appendChild(element(doc,'p','VDR seit letztem Abgleich: '+added+' neu, '+removed+' entfernt, '+changed+' umbenannt oder verschoben.'));
        }
        previous=native;
        status.textContent=native.size+' VDR-Sender geprüft · '+conflicts+' von '+chosen.size+' Kandidaten zu prüfen';
        report.appendChild(element(doc,'p','Gleiche Namen sind kein Nachweis für denselben Sender.'));
        report.appendChild(results);
      });
    }
    search.addEventListener('keydown',event=>{if(event.key==='Enter'){event.preventDefault();void load(null);}});
    host.addEventListener('toggle',()=>{if(host.open&&!page.length)void load(null);});
    reset(null);
    return {host,reset,cancel};
  }
  function renderSettings(parent,options) {
    const doc=parent.ownerDocument,api=options.api;
    const title=element(doc,'h3','IPTV'),status=element(doc,'p','Lade Quellen …');status.setAttribute('role','status');
    const activate=button(doc,'',()=>changeActivation());const picker=element(doc,'select');
    const name=element(doc,'input'),url=element(doc,'input');name.maxLength=256;url.type='password';url.autocomplete='off';url.placeholder='M3U-URL (auch mit Zugangsdaten)';
    const mode=element(doc,'select'),server=element(doc,'input'),user=element(doc,'input'),password=element(doc,'input');
    mode.appendChild(option(doc,'m3u','M3U-URL'));mode.appendChild(option(doc,'xtream-live','Xtream Codes (Live-API)'));mode.appendChild(option(doc,'xtream','Xtream Codes (M3U Plus)'));
    server.placeholder='https://anbieter.example:8443';user.type=password.type='password';
    for(const input of [server,user,password])input.autocomplete='off';
    const output=element(doc,'select');output.appendChild(option(doc,'ts','MPEG-TS'));output.appendChild(option(doc,'m3u8','HLS'));
    const direct=field(doc,'M3U-URL',url),xtream=element(doc,'div');
    for(const node of [field(doc,'Server-Adresse',server),field(doc,'Benutzername',user),field(doc,'Passwort',password),
      field(doc,'Ausgabe',output),element(doc,'p','Die Live-API übernimmt nur Live-Sender. M3U Plus lädt die Playlist. Bei HTTP werden Zugangsdaten unverschlüsselt übertragen.')])xtream.appendChild(node);
    function clearInputs(){url.value=server.value=user.value=password.value='';output.value='ts';}
    function switchMode(){clearInputs();direct.hidden=mode.value==='xtream'||mode.value==='xtream-live';xtream.hidden=!direct.hidden;}
    mode.addEventListener('change',switchMode);
    const save=button(doc,'Quelle speichern',()=>saveSource());const refresh=button(doc,'Playlist aktualisieren',()=>submit());
    const reloadButton=button(doc,'Quellen neu laden',()=>{if(operationId)void readOperation();else void reload(selected&&selected.sourceId);});const opStatus=element(doc,'p','');opStatus.setAttribute('role','status');
    const filters=element(doc,'details'),panel=element(doc,'fieldset');
    filters.appendChild(element(doc,'summary','Senderauswahl anpassen'));filters.appendChild(panel);
    const schedule=element(doc,'fieldset');
    schedule.hidden=true;
    function showSchedule(data,item,valid){
      if(!activation.desiredEnabled||!Number.isSafeInteger(data.refreshVersion))return;
      const hours=element(doc,'select');
      for(const h of ['0','6','12','24'])hours.appendChild(option(doc,h,h==='0'?'Aus':'Alle '+h+' Stunden'));
      hours.value=String(data.refreshHours);
      const note=element(doc,'p',data.refreshDue?'Geplant ab '+new Date(data.refreshDue*1000).toLocaleString('de-DE'):'Automatik ausgeschaltet.');
      const apply=button(doc,'Zeitplan speichern',async()=>{
        if(!valid()||busy||operationId)return;
        busy=true;controls();
        try{
          await api.saveIptvSource({...clientOptions(options),headers:headers()},{sourceId:item.sourceId,
            expectedRevision:item.revision,name:item.name,kind:'schedule',input:hours.value,
            generation:item.generation,version:data.refreshVersion});
          if(!valid())return;
          opStatus.textContent='Zeitplan für die Playlist gespeichert.';
          await readSelection(item,filters.open);
        }catch(_){if(valid())note.textContent='Zeitplan nicht gespeichert. Bitte Quellen neu laden.';}
        finally{busy=false;if(current())controls();}
      });
      schedule.replaceChildren(field(doc,'Playlist automatisch aktualisieren',hours),note,
        element(doc,'p','Neue Sender erscheinen in der Playlist. VDR-Sender werden weder angelegt noch gelöscht.'),apply);
      schedule.hidden=false;
    }
    const guide=element(doc,'details'),guidePanel=element(doc,'fieldset');
    guide.hidden=true;
    const catalogPanel=element(doc,'fieldset');catalogPanel.hidden=true;
    function showCatalog(config){
      catalogPanel.hidden=!config;catalogPanel.replaceChildren();
      if(!config)return;
      const enabled=element(doc,'input'),countries=element(doc,'input'),logos=element(doc,'input');
      logos.type='checkbox';logos.checked=config.logos===true;logos.className='iptv-logo-consent';
      enabled.type='checkbox';enabled.checked=config.enabled;countries.maxLength=256;countries.value=config.countries;
      countries.placeholder='DE,AT,CH (leer = alle)';
      const states={disabled:'Ausgeschaltet.',loading:'Wird geladen …',ready:'Geladen.',unavailable:'Derzeit nicht erreichbar.'};
      const note=element(doc,'p',states[config.state]||'');
      const apply=button(doc,'Senderkatalog speichern',async()=>{
        if(!current()||busy)return;
        const list=countries.value.toUpperCase().split(/[\s,;]+/).filter(Boolean);
        if(list.some(code=>!/^[A-Z]{2}$/.test(code))){note.textContent='Länder als zweistellige Kürzel angeben.';return;}
        busy=true;controls();
        try{
          const result=await api.saveIptvSource({...clientOptions(options),headers:headers()},{sourceId:'',expectedRevision:0,
            name:'catalog',kind:'catalog',input:enabled.checked?(logos.checked?'on+logos':'on')+(list.length?':'+list.join(','):''):'off',version:config.version});
          if(current())showCatalog(result.catalog);
        }catch(error){if(current())note.textContent='Nicht gespeichert. Bitte Quellen neu laden.';}
        finally{busy=false;if(current())controls();}
      });
      for(const node of [element(doc,'h4','Senderkatalog (IPTV-org)'),
        element(doc,'p','Optional. Lädt öffentliche Senderdaten von iptv-org.github.io, um Zuordnungen vorzuschlagen. Deine Playlist wird nicht übertragen.'),
        field(doc,'IPTV-org verwenden',enabled),field(doc,'Länder',countries),
        field(doc,'Fehlende Senderlogos herunterladen',logos),
        element(doc,'p','Nur mit Zustimmung: Logos kommen von i.imgur.com, upload.wikimedia.org, iptv-org.github.io, raw.githubusercontent.com oder i.postimg.cc, die dabei deine IP-Adresse sehen. Die Rechte liegen bei den Inhabern und sind nicht geprüft. Gespeicherte Kataloglogos sind nur mit Anmeldung und IPTV-Kanalzugriff abrufbar. Abschalten sperrt den Zugriff und entfernt den Cache; bei einem Löschfehler wird die Bereinigung wiederholt.'),
        apply,note])catalogPanel.appendChild(node);
    }
    guide.appendChild(element(doc,'summary','Fernsehprogramm (XMLTV)'));
    guide.appendChild(guidePanel);
    let guideRequest=null,guideProviderInput=null,discoveryRequest=null,publicationRequest=null,openDiscovery=null;
    guide.addEventListener('toggle',()=>{if(guide.open&&openDiscovery)openDiscovery();});
    function cancelGuideRequest(){if(publicationRequest)publicationRequest.abort();publicationRequest=null;if(discoveryRequest)discoveryRequest.abort();discoveryRequest=null;openDiscovery=null;if(guideRequest)guideRequest.abort();guideRequest=null;if(guideProviderInput)guideProviderInput.value="";guideProviderInput=null;}
    function renderGuideMappings(source,manual,valid,settings,onDraftChanged){
      const host=element(doc,'div'),report=element(doc,'div'),note=element(doc,'p');
      note.setAttribute('role','status');
      const search=element(doc,'input');search.type='search';search.maxLength=256;
      let cursor=null,term='',next=null,stack=[],evidence=new Map();
      const xmltvKey=/^(?=.{1,128}$)[A-Za-z0-9_][A-Za-z0-9_.-]*(@[A-Za-z0-9_][A-Za-z0-9_.-]*)?$/;
      const nativeId=/^I-1-([1-6][0-9]{4})-1$/;
      const eligible=row=>row&&row.kind==='live'&&typeof row.nativeChannelId==='string'&&nativeId.test(row.nativeChannelId)&&
        Number(row.nativeChannelId.split('-')[2])<=65535;
      const draft=()=>manual.value.split(/\r?\n/).map(s=>s.trim()).filter(Boolean);
      function setDraft(id,key){
        if(!valid()||busy||operationId)return false;
        const lines=draft(),index=lines.findIndex(s=>s.split('=')[0]===id);
        if(key){
          if(!xmltvKey.test(key)||(index<0&&lines.length>=256)){note.textContent='XMLTV-ID oder Anzahl der Zuordnungen prüfen.';return false;}
          if(index>=0)lines[index]=id+'='+key;else lines.push(id+'='+key);
        }else if(index>=0)lines.splice(index,1);
        manual.value=lines.join('\n');
        onDraftChanged();
        note.textContent='Entwurf geändert. Zum Übernehmen EPG-Einstellungen speichern.';
        return true;
      }
      const back=button(doc,'Vorherige Sender',()=>{if(stack.length)void load(stack.at(-1),term,'back');});
      const more=button(doc,'Weitere Sender',()=>{if(next!==null)void load(next,term,'next');});
      const find=button(doc,'Sender suchen',()=>void load(null,search.value.trim(),'reset'));
      const refresh=button(doc,'Zuordnungen anzeigen',()=>void load(null,search.value.trim(),'reset'));
      const configured=()=>typeof settings.guideProviderVersion==='string'&&
        /^configured:[0-9:-]+$/.test(settings.guideProviderVersion);
      const verify=button(doc,'XMLTV-Angebot prüfen',()=>void checkGuide());
      const updateButtons=()=>{back.disabled=!!guideRequest||!stack.length;more.disabled=!!guideRequest||next===null;
        find.disabled=refresh.disabled=!!guideRequest;verify.disabled=!!guideRequest||!evidence.size||!configured();};
      const clearEvidence=()=>{for(const entry of evidence.values())entry.label.replaceChildren();};
      function invalidate(){
        if(guideRequest)guideRequest.abort();guideRequest=null;clearEvidence();
        note.textContent='XMLTV-Prüfung bei Bedarf erneut starten.';updateButtons();
      }
      async function checkGuide(){
        if(!valid()||busy||operationId||guideRequest||!configured()||!evidence.size)return;
        const providerVersion=settings.guideProviderVersion,guideVersion=settings.guideVersion;
        const owner=new AbortController();guideRequest=owner;updateButtons();clearEvidence();
        const active=()=>valid()&&guideRequest===owner&&!owner.signal.aborted&&settings.guideProviderVersion===providerVersion;
        note.textContent='Gespeicherte Zuordnungen werden beim XMLTV-Anbieter geprüft …';
        const ids=[...evidence.keys()];
        try{
          const data=await api.getIptvSources({...clientOptions(options,owner.signal),cache:'no-store',query:{
            sourceId:source.sourceId,generation:source.generation,guidePreview:'1',expectedRevision:source.revision,
            guideVersion,providerVersion,nativeIds:ids.join(',')}});
          if(!active())return;
          if(!data||data.source!==source.sourceId||data.generation!==source.generation||
            data.revision!==source.revision||data.guideVersion!==guideVersion||data.provider!=='https'||
            !Array.isArray(data.rows)||data.rows.length!==ids.length||
            new Set(data.rows.map(row=>row?.nativeId)).size!==ids.length||data.rows.some(row=>!evidence.has(row?.nativeId)))
            throw new Error('Invalid XMLTV preview scope');
          const labels={valid:'vorhanden',none:'keine ID',missing:'nicht im Angebot',ambiguous:'mehrdeutig',
            incomplete:'keine vollständigen Programmdaten','invalid-programme':'ungültige Programmdaten',
            'unsupported-id':'ID-Format noch nicht unterstützt',confirmed:'bestätigt',suggested:'verfügbar'};
          const label=state=>Object.prototype.hasOwnProperty.call(labels,state)?labels[state]:'nicht bestätigt';
          for(const row of data.rows){
            const entry=evidence.get(row.nativeId);
            const current=typeof row.currentId==='string'&&xmltvKey.test(row.currentId)?row.currentId:'';
            entry.label.appendChild(element(doc,'p','XMLTV (gespeichert): '+(current?current+' – ':'')+label(row.currentState)));
            const catalog=typeof row.catalogId==='string'&&/^[A-Za-z0-9_.@-]{1,256}$/.test(row.catalogId)?row.catalogId:'';
            if(catalog)entry.label.appendChild(element(doc,'p','XMLTV-Katalog-ID: '+catalog+' – '+label(row.catalogState)));
            if(row.conflict===true)entry.label.appendChild(element(doc,'p','Abweichende Anbieter- und Katalogzuordnung.'));
            if(row.catalogState==='suggested'&&xmltvKey.test(catalog))entry.label.appendChild(button(doc,'Geprüfte ID übernehmen',()=>{
              if(!valid()||settings.guideProviderVersion!==providerVersion)return;
              const existing=draft().find(s=>s.startsWith(row.nativeId+'='))?.slice(row.nativeId.length+1);
              if(existing&&existing!==catalog){note.textContent='Vorhandene EPG-Zuordnung bleibt erhalten. Bei Bedarf die EPG-ID ausdrücklich bearbeiten.';return;}
              if(setDraft(row.nativeId,catalog))entry.input.value=catalog;
            }));
          }
          note.textContent='XMLTV-Angebot für '+ids.length+' Sender geprüft. Nur gespeicherte Zuordnungen; keine Übergabe an VDR.';
        }catch(_){if(active())note.textContent='XMLTV-Prüfung nicht bestätigt. Anbieter und Einstellungen prüfen oder später erneut versuchen.';}
        finally{if(active()){guideRequest=null;updateButtons();}}
      }

      async function load(after,query,action){
        if(!valid()||busy||operationId||guideRequest)return;
        const owner=new AbortController();guideRequest=owner;updateButtons();
        const active=()=>valid()&&guideRequest===owner&&!owner.signal.aborted;
        note.textContent='Importierte Sender werden geladen …';
        report.replaceChildren();evidence.clear();
        try{
          const data=await api.getIptvChannels({...clientOptions(options,owner.signal),query:{
            sourceId:source.sourceId,generation:source.generation,nativeOnly:'1',matches:'1',limit:50,
            ...(query?{search:query}:{}),...(after===null?{}:{after})}});
          if(!active())return;
          if(data.sourceId!==source.sourceId||data.generation!==source.generation||
            !Array.isArray(data.items)||data.items.length>50||
            (data.nextAfter!==null&&(!Number.isSafeInteger(data.nextAfter)||data.nextAfter<0||
              (after!==null&&data.nextAfter<=after))))throw new Error('Invalid EPG channel page');
          if(action==='reset')stack=[];else if(action==='next')stack.push(cursor);else if(action==='back')stack.pop();
          cursor=after;term=query;next=data.nextAfter;
          for(const row of data.items){
            if(!eligible(row))continue;
            const id=row.nativeChannelId;
            const line=element(doc,'div');
            line.appendChild(element(doc,'strong',row.name));
            const input=element(doc,'input');input.type='text';input.maxLength=128;
            input.value=draft().find(s=>s.startsWith(id+'='))?.slice(id.length+1)||'';
            input.placeholder='XMLTV-ID';
            line.appendChild(field(doc,'EPG-ID',input));
            line.appendChild(button(doc,'Zuordnung setzen',()=>{const key=input.value.trim();if(!xmltvKey.test(key)){note.textContent='Gültige XMLTV-ID eingeben.';return;}if(setDraft(id,key))input.value=key;}));
            line.appendChild(button(doc,'Zuordnung entfernen',()=>{if(setDraft(id,''))input.value='';}));
            const match=row.catalog, candidates=Array.isArray(match?.candidates)?match.candidates:[];
            if(candidates.length===1&&(match.match==='strong'||(match.match==='manual'&&match.mapped===true))){
              const candidate=candidates[0];
              if(candidate&&typeof candidate.channelId==='string'&&candidate.feedId){
                line.appendChild(element(doc,'p','Katalog: '+candidate.channelId+'@'+candidate.feedId+' – Feed-ID vom XMLTV-Import noch nicht unterstützt.'));
              } else if(candidate&&typeof candidate.channelId==='string'&&xmltvKey.test(candidate.channelId)){
                line.appendChild(element(doc,'p','Katalogvorschlag: '+candidate.channelId+' (im XMLTV-Angebot noch nicht geprüft)'));
                line.appendChild(button(doc,'Vorschlag übernehmen',()=>{
                  if(!valid())return;
                  const existing=draft().find(s=>s.startsWith(id+'='))?.slice(id.length+1);
                  if(existing&&existing!==candidate.channelId){
                    note.textContent='Vorhandene EPG-Zuordnung bleibt erhalten. Bei Bedarf die EPG-ID ausdrücklich bearbeiten.';
                    return;
                  }
                  if(setDraft(id,candidate.channelId))input.value=candidate.channelId;
                }));
              }
            } else if(match?.match==='ambiguous')line.appendChild(element(doc,'p','Mehrdeutige Katalogzuordnung – keine automatische EPG-ID.'));
            const verified=element(doc,'div');line.appendChild(verified);
            evidence.set(id,{label:verified,input});
            report.appendChild(line);
          }
          note.textContent=data.items.length?data.items.filter(eligible).length+' importierte Sender auf dieser Seite.':
            'Keine importierten Sender gefunden.';
          if(data.catalogState==='loading')note.textContent+=' Senderkatalog wird noch geladen.';
          if(data.catalogState==='unavailable')note.textContent+=' Senderkatalog momentan nicht verfügbar.';
        }catch(error){if(active()){next=null;stack=[];note.textContent='Senderzuordnungen nicht verfügbar. Bitte erneut laden.';}}
        finally{if(active()){guideRequest=null;updateButtons();}}
      }
      host.appendChild(element(doc,'h4','Senderzuordnungen'));
      host.appendChild(element(doc,'p','Nur bestätigte VDR-IPTV-Sender. Vorschläge stammen aus dem Senderkatalog, nicht aus Programmdaten des XMLTV-Anbieters.'));
      host.appendChild(field(doc,'Sendername',search));
      for(const node of [refresh,find,verify,report,back,more,note])host.appendChild(node);
      updateButtons();
      return {host,invalidate};
    }
    function renderGuideProvider(data,item,valid,onProviderChanged){
      const panel=element(doc,'div'),feedback=element(doc,'p');
      feedback.setAttribute('role','status');
      let providerVersion=data.guideProviderVersion;
      const available=()=>typeof providerVersion==='string'&&providerVersion.length<=128&&
        /^(none|configured:[0-9:-]+)$/.test(providerVersion);
      const status=element(doc,'p'),input=element(doc,'input');
      input.type='password';input.autocomplete='new-password';input.maxLength=8192;guideProviderInput=input;
      input.placeholder='https://anbieter.example/guide.xml.gz';
      const update=()=>{
        status.textContent=!available()?'XMLTV-Anbieter-Konfiguration derzeit nicht verfügbar.':
          providerVersion==='none'?'Kein XMLTV-Anbieter gespeichert.':'Private XMLTV-Adresse gespeichert.';
        save.disabled=!available();remove.disabled=!available()||providerVersion==='none';
        input.disabled=!available();
      };
      async function change(value,removing=false){
        if(!valid()||busy||operationId||!available())return;
        if(!removing&&(!value||value.length>8192||
          !/^https:\/\/[A-Za-z0-9.-]+(?::443)?(?:[/?][!-~]*)?$/.test(value)||
          /[#\\]/.test(value)||/^https:\/\/[^/?]+\/\//.test(value))){
          feedback.textContent='Gültige HTTPS-Adresse ohne Benutzerinfo oder Fragment eingeben.';return;
        }
        busy=true;controls();input.value='';onProviderChanged();
        try{
          const result=await api.saveIptvSource({...clientOptions(options),headers:headers()},
            {sourceId:item.sourceId,expectedRevision:item.revision,name:item.name,kind:'guide-provider',
              input:value,generation:item.generation,providerVersion});
          if(!valid())return;
          if(!result||result.sourceId!==item.sourceId||result.revision!==item.revision||
             result.generation!==item.generation){providerVersion='';update();throw new Error('scope');}
          providerVersion=result.guideProviderVersion;data.guideProviderVersion=providerVersion;update();onProviderChanged();
          feedback.textContent=available()?(providerVersion==='none'?'Adresse entfernt.':'Adresse gespeichert. Noch keine XMLTV-Daten abgerufen.'):
            'Aktuellen Stand bitte neu laden.';
        }catch(_){if(valid()){providerVersion='';data.guideProviderVersion='';update();onProviderChanged();feedback.textContent='Änderung nicht bestätigt. Bitte Quelle neu laden.';}}
        finally{busy=false;if(current())controls();}
      }
      const save=button(doc,'XMLTV-Adresse speichern',()=>change(input.value.trim()));
      const remove=button(doc,'XMLTV-Adresse entfernen',()=>change('off',true));
      panel.appendChild(status);
      panel.appendChild(field(doc,'XMLTV-HTTPS-Adresse',input));
      panel.appendChild(save);panel.appendChild(remove);
      panel.appendChild(element(doc,'small','Die Adresse bleibt auf dem Server. Nach einer Änderung muss das EPG-Angebot erneut geprüft und die Übergabe bestätigt werden.'));
      panel.appendChild(feedback);update();return panel;
    }
    function renderGuideBackend(item,valid){
      const host=element(doc,'div'),report=element(doc,'p');
      report.setAttribute('role','status');
      report.textContent='EPG-Server noch nicht geprüft.';
      const ext=element(doc,'p'),epgd=element(doc,'p'),checkpoint=element(doc,'p');
      let attempted=false;
      const check=button(doc,'EPG-Server erneut prüfen',()=>void discover());
      const extLabels={api_ready:'API bereit',api_detected:'API erkannt, Bereitschaft nicht bestätigt',
        api_not_ready:'API nicht bereit',not_verified:'Nicht bestätigt'};
      const epgdLabels={running_observed:'Laufender Dienst erkannt',ambiguous:'Mehrere Instanzen erkannt',
        not_observed:'Kein Dienst beobachtet',not_verified:'Nicht bestätigt'};
      const pluginLabels={observed:'XMLTV-Plugin erkannt',not_observed:'XMLTV-Plugin nicht beobachtet',
        not_verified:'XMLTV-Plugin nicht bestätigt'};
      const checkpointLabels={extepg_checkpoint:'ExtEPG',epgd_checkpoint:'epgd',
        extepg_pending:'ExtEPG – unterbrochene Übergabe',epgd_pending:'epgd – unterbrochene Übergabe',
        no_checkpoint:'Kein Übergabestand vorhanden',not_verified:'Nicht bestätigt'};
      const label=(labels,value)=>Object.prototype.hasOwnProperty.call(labels,value)?labels[value]:null;
      async function discover(){
        if(!valid()||discoveryRequest)return;
        attempted=true;
        const owner=new AbortController();discoveryRequest=owner;check.disabled=true;
        const active=()=>valid()&&discoveryRequest===owner&&!owner.signal.aborted;
        report.textContent='EPG-Server werden geprüft …';ext.textContent=epgd.textContent=checkpoint.textContent='';
        try{
          const data=await api.getIptvSources({...clientOptions(options,owner.signal),cache:'no-store',query:{
            sourceId:item.sourceId,generation:item.generation,expectedRevision:item.revision,guideDiscovery:'1'}});
          if(!active())return;
          const a=label(extLabels,data?.extepg?.state),b=label(epgdLabels,data?.epgd?.state),
            plugin=label(pluginLabels,data?.epgd?.xmltvPlugin),last=label(checkpointLabels,data?.sourcePublication);
          if(!a||!b||!plugin||!last||data.automaticSwitch!==false||data.extepg.importVerified!==false||
            data.epgd.importVerified!==false||data.epgd.publication!=='owner_integration_required')
            throw new Error('Invalid EPG discovery');
          ext.textContent='ExtEPG (lokale Standard-API): '+a;
          epgd.textContent='epgd: '+b+' · '+plugin;
          checkpoint.textContent='Letzter Übergabestand dieser Quelle: '+last;
          report.textContent='Erkennung abgeschlossen. Sie bestätigt keinen EPG-Import und ändert keinen Serverauftrag.';
        }catch(_){if(active())report.textContent='EPG-Server nicht bestätigt. Bitte bei Bedarf erneut prüfen.';}
        finally{if(active()){discoveryRequest=null;check.disabled=false;}}
      }
      openDiscovery=()=>{if(!attempted)void discover();};
      for(const node of [element(doc,'h4','EPG-Server'),report,ext,epgd,checkpoint,check,
        element(doc,'p','ExtEPG und epgd sind Alternativen. Die konfigurierte Übergabe bleibt unverändert. Für epgd muss der Channelmap-Eigentümer die Zuordnungen übernehmen.')])host.appendChild(node);
      if(guide.open)openDiscovery();
      return host;
    }
    function renderGuidePublication(data,item,valid){
      const host=element(doc,'div'),report=element(doc,'p'),approve=button(doc,'EPG übergeben',()=>void publish());
      report.setAttribute('role','status');
      let proposal=null;
      const previewButton=button(doc,'EPG-Übergabe prüfen',()=>void prepare());
      function invalidate(){
        if(publicationRequest)publicationRequest.abort();publicationRequest=null;proposal=null;
        approve.disabled=true;previewButton.disabled=false;
        report.textContent='Gespeicherte Einstellungen zunächst prüfen.';
      }
      async function prepare(){
        if(!valid()||busy||operationId||publicationRequest)return;
        if(!/^configured:[0-9:-]+$/.test(data.guideProviderVersion||'')){
          report.textContent='Zuerst die XMLTV-Adresse speichern.';return;
        }
        invalidate();
        const owner=new AbortController();publicationRequest=owner;previewButton.disabled=true;
        const providerVersion=data.guideProviderVersion,guideVersion=data.guideVersion;
        const active=()=>valid()&&publicationRequest===owner&&!owner.signal.aborted&&data.guideProviderVersion===providerVersion;
        report.textContent='Gespeicherte EPG-Zuordnungen und konfiguriertes Ziel werden geprüft …';
        try{
          const result=await api.getIptvSources({...clientOptions(options,owner.signal),cache:'no-store',query:{
            sourceId:item.sourceId,generation:item.generation,expectedRevision:item.revision,
            publicationPreview:'1',guideVersion,providerVersion}});
          if(!active())return;
          if(!result||result.source!==item.sourceId||result.generation!==item.generation||
             result.revision!==item.revision||result.guideVersion!==guideVersion||
             !['extepg','epgd'].includes(result.backend)||!['none','extepg','epgd'].includes(result.previousBackend)||
             !Number.isSafeInteger(result.mapped)||!Number.isSafeInteger(result.total)||result.total<1||
             result.mapped<0||result.mapped>result.total||
             (result.mapped===result.total?!/^[0-9a-f]{64}$/.test(result.digest):result.digest!==''))throw new Error('Invalid approval');
          const label=result.backend==='epgd'?'epgd':'ExtEPG';
          report.textContent=result.mapped+' von '+result.total+' Sendern vollständig zugeordnet · '+label+'.';
          if(!result.digest){report.textContent+=' Fehlende Zuordnungen ergänzen und erneut prüfen.';return;}
          if(result.previousBackend==='epgd'&&result.backend==='extepg'){
            report.textContent+=' Vor dem Wechsel muss der Administrator die alte epgd-Quelle entfernen.';return;
          }
          if(result.previousBackend==='extepg'&&result.backend==='epgd')
            report.textContent+=' Backend-Wechsel: bereits importierte Ereignisse bleiben bis zum Ablauf.';
          proposal={...result,providerVersion};approve.disabled=false;
        }catch(_){if(active())report.textContent='Vorschau nicht bestätigt. XMLTV-Angebot und serverseitig eingerichtetes EPG-Ziel prüfen.';}
        finally{if(active()){publicationRequest=null;previewButton.disabled=false;}}
      }
      async function publish(){
        if(!valid()||busy||operationId||!proposal||proposal.providerVersion!==data.guideProviderVersion)return;
        const previous=proposal;const switching=previous.previousBackend==='extepg'&&previous.backend==='epgd';
        if(!global.confirm(switching?'EPG an epgd übergeben und Backend wechseln? Bereits importierte Ereignisse bleiben bis zum Ablauf.':
          'Geprüfte EPG-Daten an '+(previous.backend==='epgd'?'epgd':'ExtEPG')+' übergeben?'))return;
        invalidate();
        await submit(null,{generation:item.generation,guideVersion:previous.guideVersion,
          providerVersion:previous.providerVersion,digest:previous.digest,switchBackend:switching});
      }
      for(const node of [element(doc,'h4','EPG-Übergabe'),report,previewButton,approve])host.appendChild(node);
      invalidate();return {host,invalidate};
    }
    function showGuide(data,item,valid){
      if(!activation.desiredEnabled||typeof data.guide!=='string'||!Number.isSafeInteger(data.guideVersion))return;
      const [interval,shift,pairs,selectedBackend='server']=data.guide.split('|');
      const hours=element(doc,'select'),minutes=element(doc,'input'),manual=element(doc,'textarea'),backend=element(doc,'select');
      for(const [id,title] of [['server','Servervorgabe beibehalten'],['extepg','ExtEPG'],['epgd','epgd']])backend.appendChild(option(doc,id,title));
      backend.value=selectedBackend;
      for(const h of ['0','6','12','24'])hours.appendChild(option(doc,h,h==='0'?'Aus':'Alle '+h+' Stunden'));
      hours.value=interval;
      minutes.type='number';minutes.min='-1440';minutes.max='1440';minutes.value=shift;
      manual.rows=4;manual.maxLength=32768;manual.value=pairs.split(',').join('\n');
      manual.placeholder='I-1-10001-1=One.de';
      const feedback=element(doc,'p');feedback.setAttribute('role','status');
      const apply=button(doc,'EPG-Einstellungen speichern',async()=>{
        if(!valid()||busy||operationId)return;
        const lines=manual.value.split(/\r?\n/).map(s=>s.trim()).filter(Boolean);
        if(!/^-?\d{1,4}$/.test(minutes.value)||Math.abs(Number(minutes.value))>1440){
          feedback.textContent='Zeitkorrektur zwischen −1440 und 1440 Minuten eingeben.';return;
        }
        if(lines.length>256||lines.some(s=>!/^I-1-\d{5}-1=(?=.{1,128}$)[A-Za-z0-9_][A-Za-z0-9_.-]*(@[A-Za-z0-9_][A-Za-z0-9_.-]*)?$/.test(s))||
          new Set(lines.map(s=>s.split('=')[0])).size!==lines.length){
          feedback.textContent='Pro Zeile einen VDR-Sender genau einmal angeben, z. B. I-1-10001-1=One.de';return;
        }
        const values=[hours.value,Number(minutes.value),lines.join(',')];
        if(backend.value!=='server'||selectedBackend!=='server')values.push(backend.value);
        const input=values.join('|');
        busy=true;controls();
        try{
          await api.saveIptvSource({...clientOptions(options),headers:headers()},{sourceId:item.sourceId,
            expectedRevision:item.revision,name:item.name,kind:'guide',input,generation:item.generation,version:data.guideVersion});
          if(!valid())return;
          opStatus.textContent='EPG-Einstellungen gespeichert. Ein Backend-Wechsel wird erst bei ausdrücklich bestätigter Übergabe wirksam.';
          await readSelection(item,filters.open);
        }catch(_){if(valid())feedback.textContent='Speichern fehlgeschlagen. Zuordnung prüfen und Quelle neu laden.';}
        finally{busy=false;if(current())controls();}
      });
      const [code,stamp]=String(data.guideStatus||'').split('|');
      const labels={sent:'EPG-Daten übergeben (Import nicht bestätigt)',unchanged:'Geprüft, keine Änderungen',
        failed:'Aktualisierung fehlgeschlagen',pending:'Übergabe unbestätigt – bei epgd ggf. Channelmap-Übernahme ausstehend'};
      const last=Object.prototype.hasOwnProperty.call(labels,code)&&/^\d{10}$/.test(stamp)?
        labels[code]+' · '+new Date(Number(stamp)*1000).toLocaleString('de-DE'):'Noch kein Ergebnis vom Serverauftrag.';
      const publication=renderGuidePublication(data,item,valid);
      const mappings=renderGuideMappings(item,manual,valid,data,publication.invalidate);
      for(const control of [hours,minutes,backend,manual])control.addEventListener('change',publication.invalidate);
      manual.addEventListener('input',publication.invalidate);
      guidePanel.replaceChildren(renderGuideBackend(item,valid),renderGuideProvider(data,item,valid,()=>{mappings.invalidate();publication.invalidate();}),element(doc,'p','Letzter Serverlauf (ggf. vor Anbieterwechsel):'),element(doc,'p',last),element(doc,'p','Für automatische Updates muss der Serverauftrag eingerichtet sein. Neue Zuordnungen und Zeitkorrekturen speichern und anschließend die EPG-Übergabe prüfen.'),
        element(doc,'p','Quellen-ID · '+item.sourceId+' · Revision '+item.revision),field(doc,'EPG-Server für die nächste bestätigte Übergabe',backend),
        element(doc,'p','Der bisher bestätigte Serverauftrag bleibt bis zur Freigabe erhalten. epgd benötigt die vom Administrator eingerichteten Zieldateien.'),
        field(doc,'Aktualisierung',hours),field(doc,'Zeitkorrektur in Minuten',minutes),
        element(doc,'p','Die Zuordnung erfolgt über tvg-id. Nur Abweichungen für importierte Sender eintragen.'),
        mappings.host,field(doc,'Manuelle Zuordnungen',manual),apply,feedback,publication.host);
      guide.hidden=false;
    }
    let filterEpoch=0;
    const account=element(doc,'p');account.setAttribute('role','status');
    for(const node of [title,activate,status,field(doc,'Quelle',picker),account,field(doc,'Name',name),field(doc,'Eingabe',mode),direct,xtream,save,refresh,reloadButton,opStatus,schedule,filters,guide,catalogPanel])parent.appendChild(node);
    let activation=options.activation,sources=[],selected=null,busy=false,operationId='',operationStream=null,disposed=false,epoch=0;
    const current=()=>!disposed&&parent.isConnected!==false;
    let importing=false,publishingGuide=false;
    const preview=importPreview(doc,options,current,(source,item,version)=>{
      if(source!==selected||busy||operationId||!activation.desiredEnabled)return;
      if(global.confirm('„'+item.name+'“ als neuen Kanal an die VDR-Liste anhängen? Bestehende Kanäle bleiben unverändert.'))
        return submit({generation:source.generation,entryId:item.entryId,selectionVersion:version});
    });parent.appendChild(preview.host);
    const headers=()=>options.mutationHeaders?options.mutationHeaders():{};
    function controls(){schedule.disabled=guidePanel.disabled=panel.disabled=busy||!!operationId;activate.textContent=activation.desiredEnabled?'Deaktivieren':'Aktivieren';activate.disabled=busy;save.disabled=busy;refresh.disabled=busy||!selected||!activation.desiredEnabled||!!operationId;for(const e of [picker,mode,name,url,server,user,password,output,reloadButton])e.disabled=busy;picker.disabled=save.disabled=busy||!!operationId;}
    async function readSelection(item,open){
      preview.reset(null);cancelGuideRequest();
      const request=++filterEpoch;
      const valid=()=>current()&&request===filterEpoch&&selected===item;
      filters.hidden=!item||!item.generation||!item.catalogCurrent;
      schedule.hidden=true;schedule.replaceChildren();
      guide.hidden=true;guidePanel.replaceChildren();
      filters.open=false;panel.replaceChildren();
      if(filters.hidden)return;
      panel.appendChild(element(doc,'p','Sender werden gezählt …'));
      try{
        const data=await api.getIptvSources({...clientOptions(options),query:{sourceId:item.sourceId,generation:item.generation}});
        if(!valid())return;
        if(data.sourceId!==item.sourceId||data.generation!==item.generation)throw new Error('Stale IPTV selection');
        showSchedule(data,item,valid);
        showGuide(data,item,valid);
        if(activation.desiredEnabled)preview.reset(item,data.version);
        filters.open=open||filters.open;
        renderSelection(doc,panel,data,async(input,corrections)=>{
          if(busy||operationId||!valid())return;
          busy=true;controls();
          try{
            await api.saveIptvSource({...clientOptions(options),headers:headers()},{sourceId:item.sourceId,expectedRevision:item.revision,
              name:item.name,kind:'selection',input,generation:item.generation,version:data.version,corrections});
            if(!valid())return;
            opStatus.textContent='Senderauswahl gespeichert.';
            await readSelection(item,true);
          }catch(error){if(valid())opStatus.textContent='Auswahl nicht gespeichert. Quellen neu laden und erneut versuchen.';}
          finally{busy=false;if(current())controls();}
        });
      }catch(error){if(valid())panel.replaceChildren(element(doc,'p','Senderauswahl nicht verfügbar. Bitte Quellen neu laden.'));}
    }
    function select(id,open=false){selected=sources.find(item=>item.sourceId===id)||null;name.value=selected?selected.name:'';mode.value=selected&&['xtream','xtream-live'].includes(selected.kind)?selected.kind:'m3u';
      account.textContent=accountSummary(selected);account.hidden=!account.textContent;switchMode();controls();void readSelection(selected,open);}
    async function reload(preferred,open=false){const request=++epoch;try{const data=await api.getIptvSources(clientOptions(options));if(!current()||request!==epoch||data.backendId!==options.backendId)return;
      showCatalog(data.catalog);
      sources=data.sources;picker.replaceChildren(option(doc,'','Neue Quelle'),...sources.map(item=>option(doc,item.sourceId,item.name+(item.catalogCurrent?'':' – nicht aktuell'))));
      picker.value=preferred||'';select(picker.value,open);status.textContent=sources.length+' Quellen';
    }catch(error){if(current()&&request===epoch)status.textContent=message(error);}}
    async function changeActivation(){if(!current()||busy)return;busy=true;controls();try{const result=await options.setActivation(activation.revision,!activation.desiredEnabled);if(!current())return;activation=result;void readSelection(selected,false);status.textContent='Aktivierung gespeichert';if(options.onActivationChanged)options.onActivationChanged();}catch(error){if(current())status.textContent=message(error);}finally{busy=false;if(current())controls();}}
    async function saveSource(){if(!current()||busy)return;
      const useXtream=mode.value==='xtream'||mode.value==='xtream-live';
      const input=useXtream?xtreamExport(server.value.trim(),user.value,password.value,output.value):url.value;
      if(!name.value.trim()||!input){status.textContent=useXtream?'Name, HTTP(S)-Server ohne Abfrage, Benutzername und Passwort erforderlich.':'Name und M3U-URL erforderlich.';return;}
      busy=true;controls();try{
      const result=await api.saveIptvSource({...clientOptions(options),headers:headers()},{sourceId:selected?selected.sourceId:'',expectedRevision:selected?selected.revision:0,name:name.value,kind:useXtream?mode.value:'m3u-url',input});
      clearInputs();if(!current())return;await reload(result.sourceId);
      if(current()&&options.onActivationChanged)options.onActivationChanged();
    }catch(error){if(current())status.textContent=message(error);}finally{busy=false;if(current())controls();}}
    async function readOperation(){const id=operationId;if(!current()||!id)return;try{const response=await api.getOperation({operationId:id,cache:'no-store'});if(!current()||operationId!==id)return;const data=response.data;
      if(!data||data.operationId!==id||data.backendId!==options.backendId)return;
      if(['accepted','queued','dispatching','executed_unverified'].includes(data.state)){opStatus.textContent=publishingGuide?'EPG-Übergabe läuft …':importing?'VDR-Import wird geprüft …':'Playlist wird aktualisiert …';return;}
      operationId='';close(operationStream);operationStream=null;
      if(publishingGuide){
        publishingGuide=false;controls();
        opStatus.textContent=data.state==='succeeded'?'EPG-Übergabeauftrag ausgeführt. Nativen Import nicht bestätigt. Details unter Fernsehprogramm.':
          data.state==='outcome_unknown'?'EPG-Übergabe nicht bestätigt. Serverstatus prüfen; nicht automatisch wiederholen.':
          'EPG-Übergabe nicht ausgeführt. Neue Vorschau erstellen.';
        await reload(selected&&selected.sourceId);return;
      }
      if(importing){
        importing=false;controls();
        opStatus.textContent=data.state==='succeeded'?'VDR-Kanal bestätigt.':data.state==='outcome_unknown'?
          'Import nicht bestätigt. Bitte VDR-Kanäle prüfen.':'Import fehlgeschlagen. Lokalen VDR, IPTV-Plugin und TS-Format prüfen.';
        await reload(selected&&selected.sourceId);return;
      }
      opStatus.textContent=data.state==='succeeded'?'Playlist aktualisiert.':data.state==='outcome_unknown'?'Ergebnis nicht bestätigt.':'Aktualisierung fehlgeschlagen. Bisheriger Katalog bleibt erhalten.';controls();await reload(selected&&selected.sourceId,data.state==='succeeded');
    }catch(error){if(current()&&operationId===id)opStatus.textContent='Auftragsstatus nicht verfügbar. '+message(error);}}
    async function submit(candidate,guideCandidate){if(!current()||busy||operationId||!selected||!activation.desiredEnabled)return;busy=true;controls();try{
      const request={...clientOptions(options),headers:headers(),idempotencyKey:refreshKey()};
      const body={sourceId:selected.sourceId,expectedRevision:selected.revision};
      const result=guideCandidate?await api.publishIptvGuide(request,{...body,...guideCandidate}):
        candidate?await api.importIptvChannel(request,{...body,...candidate}):await api.refreshIptvSource(request,body);
      importing=!!candidate;publishingGuide=!!guideCandidate;
      if(!current())return;operationId=result.operationId;preview.reset(null);opStatus.textContent=publishingGuide?'EPG-Übergabe läuft …':importing?'VDR-Import läuft …':'Playlist wird aktualisiert …';
      operationStream=options.createOperationSource?options.createOperationSource(operationId):null;
      if(operationStream){operationStream.onopen=()=>void readOperation();listen(operationStream,'operation',event=>{try{if(JSON.parse(event.data).operationId===operationId)void readOperation();}catch(_){}});listen(operationStream,'resync',()=>void readOperation());}
      await readOperation();
    }catch(error){if(current())opStatus.textContent=message(error);}finally{busy=false;if(current())controls();}}
    picker.addEventListener('change',()=>select(picker.value));
    switchMode();controls();void reload();
    return {dispose(){disposed=true;++epoch;preview.cancel();cancelGuideRequest();clearInputs();close(operationStream);operationStream=null;}};
  }
  global.VdrSuiteIptv=Object.freeze({mount,homeFavorites,renderSettings,catalogEvents,operationEvents});
})(window);
