(function(global){
  'use strict';
  function mount(host,options) {
    const doc=host.ownerDocument,api=options.api,backendId=options.backendId;
    const en=String(options.locale||'').startsWith('en');
    const features=options.providerFeatures||{};
    const word=(de,english)=>en?english:de;
    function node(tag,text,cls) {
      const e=doc.createElement(tag);if(text!==undefined)e.textContent=text;if(cls)e.className=cls;return e;
    }
    function button(parent,text,click) {
      const e=node('button',text);e.type='button';e.addEventListener('click',click);parent.appendChild(e);return e;
    }
    if(!doc.getElementById('suite-music-style')) {
      const css=node('style');css.id='suite-music-style';
      css.textContent='.suite-music{grid-column:1/-1;width:100%;min-width:0;padding:1rem;box-sizing:border-box}'+
        '.suite-music nav,.suite-music-controls,.suite-music-pages{display:flex;flex-wrap:wrap;gap:.55rem;margin:.75rem 0}'+
        '.suite-music-replay-controls{display:grid;grid-template-columns:repeat(6,minmax(0,1fr));gap:.5rem;margin:.75rem 0}'+
        '.suite-music-replay-controls button{min-width:0;overflow-wrap:anywhere;padding:.6rem .25rem}'+
        '.suite-music-progress{display:block;width:100%;margin:.5rem 0;accent-color:#40d8e9}'+
        '.suite-music button{font:inherit;color:inherit;background:#262b34;border:1px solid #48505c;border-radius:999px;padding:.55rem .9rem;cursor:pointer}'+
        '.suite-music button:focus-visible{outline:3px solid #40d8e9;outline-offset:2px}.suite-music button[aria-pressed=true]{border-color:#40d8e9}'+
        '.suite-music-player{display:grid;grid-template-columns:minmax(0,1fr) minmax(140px,300px);gap:1rem;align-items:start}'+
        '.suite-music-cover{width:100%;aspect-ratio:1;object-fit:contain;background:#15191f;border-radius:14px}'+
        '.suite-music-album-preview{max-width:220px;display:block;margin:.75rem auto}'+
        '.suite-music[data-music-view=cover] .suite-music-player{grid-template-columns:1fr}'+
        '.suite-music[data-music-view=cover] .suite-music-player .suite-music-cover{max-width:520px;justify-self:center}'+
        '.suite-music-rows{display:grid;gap:.5rem}.suite-music-row{display:flex;flex-wrap:wrap;gap:.5rem;align-items:center}'+
        '.suite-music-row button:first-child{flex:1;text-align:left;border-radius:12px;min-width:10rem}'+
        '.suite-music-status{min-height:1.4em}.suite-music [hidden]{display:none!important}'+
        '@media(max-width:600px){.suite-music-player{grid-template-columns:minmax(0,1fr) 100px}.suite-music-replay-controls{grid-template-columns:repeat(3,minmax(0,1fr))}.suite-music{padding:.5rem}}';
      doc.head.appendChild(css);
    }
    const root=node('section',undefined,'suite-music'), player=node('div',undefined,'suite-music-player');
    const info=node('div'), cover=node('img',undefined,'suite-music-cover');
    cover.alt=word('Albumcover','Album cover');cover.hidden=true;
    const now=node('h3',word('Wiedergabe','Now playing')),detail=node('p','');
    const progress=node('progress',undefined,'suite-music-progress');progress.hidden=true;
    progress.setAttribute('aria-label',word('Wiedergabeposition (letzte Meldung)','Playback position (last report)'));
    const playerStatus=node('p','','suite-music-status'),controls=node('div',undefined,'suite-music-replay-controls');
    const viewControls=node('div',undefined,'suite-music-replay-controls');
    const commandStatus=node('p','','suite-music-status');commandStatus.setAttribute('role','status');
    playerStatus.setAttribute('role','status');info.append(now,detail,progress,playerStatus,commandStatus,controls,viewControls);player.append(info,cover);
    const scanPanel=node('section'),scanStatus=node('p','');
    scanStatus.setAttribute('role','status');
    if(features.scan===true){
      scanPanel.append(node('h3',word('Bibliotheksscan','Library scan')),scanStatus);
      const scanControls=node('div',undefined,'suite-music-controls');
      button(scanControls,word('Bibliothek aktualisieren','Update library'),()=>command('scanMusic',{action:'incremental'}));
      button(scanControls,word('Vollständiger Scan','Full scan'),()=>command('scanMusic',{action:'full'}));
      button(scanControls,word('Scan abbrechen','Cancel scan'),()=>command('scanMusic',{action:'cancel'}));
      scanPanel.appendChild(scanControls);
    }
    const nav=node('nav'),search=node('form'),input=node('input');input.type='search';
    input.placeholder=word('Musik suchen','Search music');input.setAttribute('aria-label',input.placeholder);
    const submit=node('button',word('Suchen','Search'));submit.type='submit';search.append(input,submit);
    const heading=node('h3'),status=node('p','','suite-music-status'),rows=node('div',undefined,'suite-music-rows'),pages=node('div',undefined,'suite-music-pages');
    const albumCover=node('img',undefined,'suite-music-cover suite-music-album-preview');
    albumCover.alt=word('Cover des ausgewählten Albums','Selected album cover');albumCover.hidden=true;
    const playlistTools=node('div',undefined,'suite-music-controls'),playlistName=node('input');
    const nameLabel=node('label',word('Playlistname','Playlist name'));
    playlistName.type='text';playlistName.setAttribute('aria-label',nameLabel.textContent);
    nameLabel.appendChild(playlistName);playlistTools.appendChild(nameLabel);
    const createPlaylist=button(playlistTools,word('Playlist erstellen','Create playlist'),()=>namedEdit('createPlaylist',{}));
    playlistTools.hidden=true;
    status.setAttribute('role','status');root.append(node('h2',word('Musik','Music')),player,nav,search,heading,albumCover,playlistTools,status,rows,pages);
    if(features.scan===true)root.appendChild(scanPanel);
    host.replaceChildren(root);
    let disposed=false,source=null,busy=false,pendingPlayback=false,pendingPage=false,mutationBusy=false;
    let playback=null,route={kind:features.catalog===true?'albums':features.queue===true?'queue':features.lyrics===true?'lyrics':'player',query:{},label:features.catalog===true?word('Alben','Albums'):features.queue===true?word('Warteschlange','Queue'):features.lyrics===true?word('Songtexte','Lyrics'):word('Wiedergabe','Playback'),offset:0},revision=0,page=null,history=[],lastArtwork='',lastAlbumArtwork='',pageStale=false;
    const opts=query=>({backendId,cache:'no-store',...(query?{query}:{})});
    const errorText=e=>String(e&&e.payload&&e.payload.error&&e.payload.error.code||e&&e.message||e);
    function revoked(error){
      if(![401,403,404].includes(error&&error.status))return false;
      if(error.status===404&&error.payload&&error.payload.error&&error.payload.error.code!=='music_disabled')return false;
      if(options.onRevoked)options.onRevoked();return true;
    }
    function artwork(id){
      if(features.artwork!==true||!id||id===lastArtwork)return;lastArtwork=id;cover.hidden=false;cover.src=api.musicArtworkUrl(opts({trackId:id}));
    }
    cover.addEventListener('error',()=>{cover.hidden=true;lastArtwork='';});
    function previewAlbum(id){
      if(features.artwork!==true||!id){albumCover.hidden=true;lastAlbumArtwork='';return;}
      if(id===lastAlbumArtwork)return;
      lastAlbumArtwork=id;albumCover.src=api.musicArtworkUrl(opts({trackId:id}));albumCover.hidden=false;
    }
    albumCover.addEventListener('error',()=>{albumCover.hidden=true;lastAlbumArtwork='';});
    const clock=ms=>Number.isFinite(ms)&&ms>=0?Math.floor(ms/60000)+':'+String(Math.floor(ms/1000)%60).padStart(2,'0'):'—';
    controls.hidden=features.nativeControl!==true;
    button(controls,word('Vorheriger Titel','Previous'),()=>command('controlMusic',{action:'previous'}));
    button(controls,'−10 s',()=>command('controlMusic',{action:'seekRelative',seconds:-10}));
    const pause=button(controls,word('Wiedergabe','Play'),()=>command('controlMusic',{action:playback&&playback.mode==='playing'?'pause':'play'}));
    button(controls,'Stop',()=>command('controlMusic',{action:'stop'},true));
    button(controls,'+10 s',()=>command('controlMusic',{action:'seekRelative',seconds:10}));
    button(controls,word('Nächster Titel','Next'),()=>command('controlMusic',{action:'next'}));
    button(viewControls,'Player',()=>open('player',{},word('Wiedergabe','Playback')));
    if(features.lyrics===true)button(viewControls,word('Songtexte','Lyrics'),()=>open('lyrics',{},word('Songtexte','Lyrics')));
    if(features.artwork===true)button(viewControls,'Cover',()=>open('cover',{},'Cover'));
    if(features.catalog===true)button(viewControls,word('Musik','Music'),()=>backToLibrary());
    const repeat=button(viewControls,word('Wiederholen','Repeat'),()=>command('controlMusic',{action:'setRepeat',enabled:!(playback&&playback.repeat)}));
    const shuffle=button(viewControls,word('Zufall','Shuffle'),()=>command('controlMusic',{action:'setShuffle',enabled:!(playback&&playback.shuffle)}));
    repeat.hidden=shuffle.hidden=features.nativeControl!==true;
    function paintPlayback(old){
      now.textContent=playback.title||word('Keine Wiedergabe','Nothing playing');
      const scanLabels={idle:word('Bereit','Idle'),running:word('Scan läuft','Scan running'),complete:word('Scan abgeschlossen','Scan complete'),cancelled:word('Scan abgebrochen','Scan cancelled'),failed:word('Scan fehlgeschlagen','Scan failed')};
      scanStatus.textContent=scanLabels[playback.scan]||word('Scanstatus unbekannt','Scan state unknown');
      detail.textContent=[playback.artist,word('Position (letzte Meldung)','Position (last report)')+': '+clock(playback.positionAnchorMs)+' / '+clock(playback.durationMs),word('Warteschlange','Queue')+': '+playback.selected+' / '+playback.count].filter(Boolean).join(' · ');
      const duration=playback.durationMs,position=playback.positionAnchorMs;
      progress.hidden=!(Number.isFinite(duration)&&duration>0&&Number.isFinite(position)&&position>=0);
      if(!progress.hidden){progress.max=duration;progress.value=Math.min(position,duration);}
      pause.textContent=playback.mode==='playing'?'Pause':word('Wiedergabe','Play');
      repeat.setAttribute('aria-pressed',String(!!playback.repeat));shuffle.setAttribute('aria-pressed',String(!!playback.shuffle));
      if(!old||old.trackId!==playback.trackId){if(playback.trackId)artwork(playback.trackId);else {cover.hidden=true;lastArtwork='';}}
    }
    async function command(method,body,returnLibrary=false){
      if(disposed||mutationBusy)return;mutationBusy=true;
      try{
        await api[method]({...opts(),headers:options.mutationHeaders?options.mutationHeaders():{}},body);
        if(disposed)return;
        commandStatus.textContent=method==='editMusic'?word('Änderung bestätigt','Edit confirmed'):word('Auftrag angenommen – Status wird gelesen','Request accepted – reading state');
        if(returnLibrary&&!libraryRoute(route.kind))backToLibrary();
        refresh(true,true);
      }catch(e){if(!disposed){commandStatus.textContent=word('Aktion nicht bestätigt: ','Action not confirmed: ')+errorText(e);refresh(true,method==='editMusic');}}
      finally{mutationBusy=false;}
    }
    function namedEdit(action,fields){
      const name=String(playlistName.value||'');
      if(!name.trim()){commandStatus.textContent=word('Playlistname fehlt','Enter a playlist name');playlistName.focus();return;}
      command('editMusic',{action,...fields,name});
    }
    function navigate(next){
      route=next;++revision;page=null;rows.replaceChildren();pages.replaceChildren();heading.textContent=route.label;
      root.dataset.musicView=route.kind;previewAlbum(null);
      playlistTools.hidden=features.catalogEdit!==true||!['tracks','playlists'].includes(route.kind);
      createPlaylist.hidden=route.kind!=='playlists';
      status.textContent=word('Wird geladen …','Loading …');refresh(false,true);
    }
    function open(kind,query,label,push=true){
      if(push)history.push(route);navigate({kind,query:query||{},label,offset:0});
    }
    function libraryRoute(kind){return ['albums','artists','tracks','genres','playlists'].includes(kind);}
    function backToLibrary(){
      if(libraryRoute(route.kind))return;
      while(history.length){const prior=history.pop();if(libraryRoute(prior.kind)){navigate(prior);return;}}
      if(features.catalog===true)open('albums',{},word('Alben','Albums'),false);
      else open('player',{},word('Wiedergabe','Playback'),false);
    }
    for(const [kind,de,english] of [['albums','Alben','Albums'],['artists','Interpreten','Artists'],['tracks','Titel','Tracks'],['genres','Genres','Genres'],['playlists','Playlists','Playlists'],['queue','Warteschlange','Queue']])
      if(features[kind==='queue'||kind==='lyrics'?kind:'catalog']===true)
        button(nav,word(de,english),()=>open(kind,{},word(de,english)));
    search.hidden=features.catalog!==true;
    if(features.catalog===true)button(nav,word('Favoriten','Favorites'),()=>open('tracks',{favorites:true},word('Favoriten','Favorites')));
    button(nav,word('Zurück','Back'),()=>{if(history.length)navigate(history.pop());});
    search.addEventListener('submit',e=>{e.preventDefault();const q=input.value.trim();open('tracks',q?{search:q}:{},word('Suche','Search'));});
    function play(kind,id,enqueue=false){
      if(id&&features.catalogPlay===true&&(kind!=='album'||features.albumPlay===true))command('playMusic',{kind,[kind==='album'?'albumId':kind==='playlist'?'playlistId':'trackId']:id,enqueue});
    }
    const label=item=>[item.title,item.artist||item.albumArtist,item.trackCount===undefined?'':item.trackCount+' '+word('Titel','tracks')].filter(Boolean).join(' · ');
    function paintPage(data){
      const active=doc.activeElement,key=active&&rows.contains(active)?active.dataset.musicKey:null,next=[];
      if(route.kind==='lyrics'){
        const lines=data.lines||[],anchor=playback&&playback.positionAnchorMs;
        let selected=-1;
        if(Number.isFinite(anchor))for(let i=0;i<lines.length;i++)if(Number.isFinite(lines[i].timeMs)&&lines[i].timeMs<=anchor)selected=i;
        for(const [index,line] of lines.entries()){
          const lyric=node('p',line.timeMs===null?line.text:clock(line.timeMs)+'  '+line.text);
          if(index===selected){lyric.setAttribute('aria-current','true');lyric.style&&(lyric.style.fontWeight='bold');}
          next.push(lyric);
        }
        status.textContent=data.state==='pending'?word('Songtext wird geladen …','Loading lyrics …'):data.state==='notCurrent'?word('Titel gewechselt','Track changed'):next.length?'':word('Kein Songtext','No lyrics');
      }else{
        for(const [index,item] of (data.items||[]).entries()){
          const row=node('div',undefined,'suite-music-row'),kind=route.kind;
          const primary=button(row,label(item),()=>{
            if(kind==='albums'&&item.albumId&&features.albumIdentity===true)open('tracks',{albumId:item.albumId},item.title);
            else if(kind==='artists'&&features.filteredAlbums===true)open('albums',{artist:item.title},item.title);
            else if(kind==='genres')open('tracks',{genre:item.title},item.title);
            else if(kind==='playlists'&&item.playlistId)open('tracks',{playlistId:item.playlistId},item.title);
            else if(kind==='tracks')play('track',item.trackId);
          });
          primary.dataset.musicKey=JSON.stringify([kind,item.albumId||item.playlistId||item.trackId||item.title,item.position||index]);
          if(kind==='queue'){primary.textContent=(item.position===data.selected?'▶ ':'')+item.position+'. '+label(item);primary.disabled=true;}
          if(kind==='albums')primary.addEventListener('focus',()=>previewAlbum(item.artworkTrackId));
          const id=kind==='albums'?item.albumId:kind==='playlists'?item.playlistId:kind==='tracks'?item.trackId:null,playKind=kind==='albums'?'album':kind==='playlists'?'playlist':'track';
          if(id&&features.catalogPlay===true&&(kind!=='albums'||features.albumPlay===true)){button(row,'▶',()=>play(playKind,id)).setAttribute('aria-label',word('Abspielen','Play')+' '+item.title);
            button(row,'+',()=>play(playKind,id,true)).setAttribute('aria-label',word('Zur Warteschlange','Enqueue')+' '+item.title);}
          if(features.catalogEdit===true&&kind==='tracks'&&item.trackId){
            button(row,item.favorite?'♥':'♡',()=>command('editMusic',{action:'setFavorite',trackId:item.trackId,favorite:!item.favorite})).setAttribute('aria-label',word('Favorit umschalten','Toggle favorite'));
            button(row,word('Zu Playlist hinzufügen','Add to playlist'),()=>namedEdit('appendTrack',{trackId:item.trackId}));
            if(route.query.playlistId){
              const fields={playlistId:route.query.playlistId,trackId:item.trackId};
              button(row,word('Nach oben','Move up'),()=>command('editMusic',{action:'moveUp',...fields}));
              button(row,word('Nach unten','Move down'),()=>command('editMusic',{action:'moveDown',...fields}));
              button(row,word('Entfernen','Remove'),()=>command('editMusic',{action:'removeTrack',...fields}));
            }
          }
          if(features.catalogEdit===true&&kind==='playlists'&&item.playlistId){
            button(row,word('Umbenennen','Rename'),()=>namedEdit('renamePlaylist',{playlistId:item.playlistId}));
            button(row,word('Löschen','Delete'),()=>{if(global.confirm(word('Playlist löschen?','Delete playlist?')+' '+item.title))command('editMusic',{action:'deletePlaylist',playlistId:item.playlistId});});
          }
          next.push(row);
        }
        status.textContent=next.length?'':word('Keine Einträge','No entries');
      }
      rows.replaceChildren(...next);
      if(route.kind==='albums'&&!key)previewAlbum((data.items||[])[0]?.artworkTrackId);
      if(key)for(const row of next)for(const child of row.children||[])if(child.dataset.musicKey===key)child.focus();
      pages.replaceChildren();
      if(route.offset>0)button(pages,word('Vorherige Seite','Previous page'),()=>changePage(-12));
      if(data.more)button(pages,word('Nächste Seite','Next page'),()=>changePage(12));
    }
    function changePage(delta){route={...route,offset:Math.max(0,route.offset+delta)};++revision;refresh(false,true);}
    async function drain(){
      if(busy||disposed)return;busy=true;
      try{
        while(!disposed&&(pendingPlayback||pendingPage)){
          const readPlayback=pendingPlayback,readPage=pendingPage;pendingPlayback=false;pendingPage=false;
          if(readPlayback)try{
            const result=await api.getMusicPlayback(opts());if(disposed)return;
            if(!result.playback)throw Error('Missing playback state');
            const old=playback;playback=result.playback;paintPlayback(old);playerStatus.textContent='';
            if(pageStale||!old||old.libraryRevision!==playback.libraryRevision||
              (route.kind==='queue'&&old.queueRevision!==playback.queueRevision)||route.kind==='lyrics'){
              if(old&&route.offset&&((route.kind==='queue'&&old.queueRevision!==playback.queueRevision)||(route.kind==='lyrics'&&old.trackId!==playback.trackId))){route={...route,offset:0};++revision;}
              pendingPage=true;
            }
          }catch(e){if(disposed)return;if(revoked(e))return;playerStatus.textContent=word('Status nicht verfügbar: ','State unavailable: ')+errorText(e);}
          if(readPage||pendingPage){
            pendingPage=false;const request=route,version=revision,q={...request.query,offset:request.offset,limit:12};
            if(request.kind==='player'||request.kind==='cover'){rows.replaceChildren();pages.replaceChildren();status.textContent='';continue;}
            if(request.kind==='lyrics'){
              if(!playback||!playback.trackId){rows.replaceChildren();pages.replaceChildren();status.textContent=word('Kein aktueller Bibliothekstitel','No current library track');continue;}
              q.trackId=playback.trackId;
            }
            try{
              const data=await api.getMusicCatalog(request.kind,opts(q));if(disposed)return;if(version!==revision)continue;
              if(page&&request.offset&&((request.kind==='queue'&&page.queueRevision!==data.queueRevision)||(request.kind==='lyrics'&&page.revision!==data.revision))){route={...route,offset:0};++revision;pendingPage=true;continue;}
              page=data;pageStale=false;heading.textContent=route.label;paintPage(data);
            }catch(e){if(disposed)return;if(version!==revision)continue;if(revoked(e))return;pageStale=true;status.textContent=word('Abruf fehlgeschlagen – bisherige Daten bleiben erhalten: ','Read failed – previous data retained: ')+errorText(e);}
          }
        }
      }finally{busy=false;}
    }
    function refresh(readPlayback=true,readPage=true){if(disposed)return;pendingPlayback||=readPlayback;pendingPage||=readPage;void drain();}
    if(options.createSource)source=options.createSource();
    if(source){
      source.onopen=()=>refresh(true,true);source.addEventListener('resync',()=>refresh(true,true));
      source.addEventListener('update',e=>{let hint;try{hint=JSON.parse(e.data);}catch(_){return;}if(hint&&hint.backendId===backendId&&Array.isArray(hint.changedDomains)&&hint.changedDomains.includes('music'))refresh(true,false);});
    }
    heading.textContent=route.label;root.dataset.musicView=route.kind;refresh();
    return {dispose(){disposed=true;if(source)source.close();if(root.parentNode===host)root.remove();}};
  }
  const api=Object.freeze({mount});
  global.VdrSuiteMusic=api;
  if(global.VdrSuitePlatform)global.VdrSuitePlatform.registerModule('music',api);
})(window);
