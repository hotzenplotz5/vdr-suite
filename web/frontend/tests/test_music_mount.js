'use strict';
const assert=require('node:assert/strict'),fs=require('node:fs'),vm=require('node:vm');
class El{
  constructor(doc,tag){this.ownerDocument=doc;this.tagName=tag;this.children=[];this.dataset={};this.handlers={};this.style={};this.textContent='';}
  appendChild(e){this.children.push(e);e.parentNode=this;return e;}
  append(...els){els.forEach(e=>this.appendChild(e));}
  insertBefore(e,before){const i=this.children.indexOf(before);assert(i>=0);this.children.splice(i,0,e);e.parentNode=this;return e;}
  replaceChildren(...els){this.children.forEach(e=>{e.parentNode=null;e.detachments=(e.detachments||0)+1;});this.children=[];this.append(...els);}
  setAttribute(k,v){this[k]=v;}
  removeAttribute(k){delete this[k];}
  pause(){this.paused=true;}
  play(){this.paused=false;return Promise.resolve();}
  load(){}
  addEventListener(k,f){(this.handlers[k]||=[]).push(f);}
  emit(k,event={}){for(const f of this.handlers[k]||[])f({preventDefault(){},...event});}
  contains(el){return this===el||this.children.some(e=>e.contains(el));}
  find(fn){if(fn(this))return this;for(const e of this.children){const found=e.find(fn);if(found)return found;}return null;}
  focus(){this.ownerDocument.activeElement=this;this.emit('focus');}
  remove(){if(this.parentNode){this.parentNode.children=this.parentNode.children.filter(e=>e!==this);this.parentNode=null;}}
}
const doc={createElement(tag){return new El(this,tag);},getElementById(id){return this.head.find(e=>e.id===id);}};
doc.head=doc.createElement('head');const host=doc.createElement('main'),window={};
vm.runInNewContext(fs.readFileSync('web/frontend/modules/music.js','utf8'),{window});
const flush=()=>new Promise(r=>setImmediate(r));
async function run(){
  const calls=[],handlers={},source={closed:false,addEventListener(k,f){handlers[k]=f;},close(){this.closed=true;}};
  let playback={mode:'playing',trackId:'9223372036854775807',title:'Current',artist:'Artist',positionAnchorMs:1000,durationMs:60000,selected:1,count:2,queueRevision:'1',libraryRevision:'1',scan:'idle'},fail=false,favorite=false,editFail=false;
  const api={
    getMusicPlayback:async o=>{calls.push(['state',o.backendId]);return {playback};},
    getMusicCatalog:async(kind,o)=>{calls.push([kind,o.backendId,{...o.query}]);if(fail)throw Error('offline');return kind==='lyrics'?{state:'ready',lines:[{timeMs:1000,text:'Line'}]}:kind==='albums'?{items:[{title:'Album',albumArtist:'Artist',albumId:'opaque',artworkTrackId:'5',trackCount:2}],more:true}:kind==='playlists'?{items:[{title:'Mix',playlistId:'opaque-list',trackCount:1}],more:false}:kind==='queue'?{queueRevision:playback.queueRevision,selected:1,items:[{title:'Queued',position:1}],more:false}:{items:[{title:'Song',trackId:'9223372036854775807',favorite,durationMs:183000,number:7,disc:2,year:1994}],more:false};},
    musicArtworkUrl:o=>'/art/'+o.query.trackId,
    playMusic:async(o,b)=>calls.push(['play',o.backendId,{...b},o.headers]),
    controlMusic:async(o,b)=>calls.push(['control',o.backendId,{...b},o.headers]),
    editMusic:async(o,b)=>{calls.push(['edit',o.backendId,{...b},o.headers]);if(editFail)throw Error('offline');if(b.action==='setFavorite')favorite=b.favorite;},
    scanMusic:async(o,b)=>calls.push(['scan',o.backendId,{...b},o.headers])
  };
  const mounted=window.VdrSuiteMusic.mount(host,{api,backendId:'local',locale:'en',providerFeatures:{scan:true,catalog:true,catalogEdit:true,nativeControl:true,artwork:true,catalogPlay:true,albumIdentity:true,albumPlay:true,filteredAlbums:true,queue:true,lyrics:true},createSource:()=>source,mutationHeaders:()=>({'X-CSRF-Token':'fixture'})});
  let extraHost=null;
  const byText=t=>host.find(e=>e.tagName==='button'&&(e.textContent===t||e['aria-label']===t))||(extraHost&&extraHost.find(e=>e.tagName==='button'&&(e.textContent===t||e['aria-label']===t)));
  await flush();assert.equal(calls.filter(c=>c[0]==='albums').length,1);
  const album=byText('Album · Artist · 2 tracks');assert(album);album.focus();
  const playerCover=host.find(e=>e.tagName==='img'&&e.className==='suite-music-cover');
  let albumCover=host.find(e=>e.tagName==='img'&&e.className.includes('suite-music-album-preview'));
  assert.equal(playerCover.src,'/art/9223372036854775807','browsing albums cannot replace the playing track artwork');
  assert.equal(albumCover.hidden,true,'album list has no detached focus preview');
  const cardCover=host.find(e=>e.className==='suite-music-cover suite-music-card-cover');assert.equal(cardCover.src,'/art/5');
  assert.equal(album.parentNode.className,'suite-music-album-card');
  assert(host.find(e=>e['aria-current']==='page'&&e.textContent==='Albums'));
  cardCover.emit('load');assert.equal(cardCover.hidden,false);
  const progress=host.find(e=>e.tagName==='progress');assert.equal(progress.value,1000);assert.equal(progress.max,60000);
  const transport=byText('Previous').parentNode.children.map(e=>e.textContent);
  assert.deepEqual(transport,['Previous','−10 s','Pause','Stop','+10 s','Next']);
  const views=byText('Player').parentNode.children.map(e=>e.textContent);
  assert.deepEqual(views,['Player','Lyrics','Cover','Music','Repeat','Shuffle']);
  album.emit('click');await flush();assert.equal(calls.at(-1)[2].albumId,'opaque');
  albumCover=host.find(e=>e.tagName==='img'&&e.className.includes('suite-music-album-preview'));assert.equal(albumCover.src,'/art/5');
  assert.equal(host.find(e=>e.className==='suite-music-album-header').hidden,false);
  albumCover.emit('load');assert.equal(albumCover.hidden,false);
  assert.equal(byText('Albums')['aria-current'],'page');assert.equal(byText('Tracks')['aria-current'],undefined);
  const albumRows=host.find(e=>e.className==='suite-music-rows');
  assert.equal(albumRows.dataset.layout,'album-tracks');
  assert.equal(host.find(e=>e.className==='suite-music-album-track-heading').hidden,false);
  const songRow=byText('Song').parentNode;
  const taggedPosition=songRow.find(e=>e.className==='suite-music-track-position');
  assert.equal(taggedPosition.textContent,'7');assert.equal(taggedPosition.title,'Disc 2 · Track number');
  assert.equal(songRow.find(e=>e.className==='suite-music-item-subtitle').textContent,'Disc 2 · 1994');
  assert.equal(songRow.find(e=>e.className==='suite-music-track-duration').textContent,'3:03');
  byText('Song').emit('click');await flush();assert(calls.some(c=>c[0]==='play'&&c[2].trackId==='9223372036854775807'&&c[3]['X-CSRF-Token']==='fixture'));
  const count=calls.length;handlers.update({data:JSON.stringify({backendId:'other',changedDomains:['music']})});await flush();assert.equal(calls.length,count);
  byText('Queue').emit('click');await flush();assert(byText('▶ 1. Queued'));
  assert.equal(host.find(e=>e.className==='suite-music-album-track-heading').hidden,true);
  playback={...playback,queueRevision:'2'};handlers.update({data:JSON.stringify({backendId:'local',changedDomains:['music']})});await flush();assert.equal(calls.at(-1)[0],'queue');
  byText('Lyrics').emit('click');await flush();assert(host.find(e=>e.textContent==='0:01  Line'&&e['aria-current']==='true'));
  assert.equal(host.find(e=>e.className==='suite-music-lyrics-heading').textContent,'Lyrics · TV');
  assert.equal(host.find(e=>e.className==='suite-music-lyric-line')['aria-current'],'true');
  fail=true;handlers.resync({});await flush();assert(host.find(e=>e.textContent==='0:01  Line'),'retain successful lyrics on transient failure');
  fail=false;byText('Stop').emit('click');await flush();assert(calls.some(c=>c[0]==='control'&&c[2].action==='stop'));assert(byText('Song'),'stop restores library context');
  byText('Player').emit('click');await flush();
  byText('Cover').emit('click');await flush();assert.equal(host.children[0].dataset.musicView,'cover');
  byText('Stop').emit('click');await flush();assert(byText('Song'),'stop from cover/player returns to the preceding library');
  const favoriteButton=()=>byText('Toggle favorite');
  assert.equal(favoriteButton()['aria-pressed'],'false');assert.equal(favoriteButton().parentNode.className,'suite-music-item-actions');
  favoriteButton().emit('click');await flush();assert.equal(favoriteButton()['aria-pressed'],'true');
  assert(calls.some(c=>c[0]==='edit'&&c[2].action==='setFavorite'&&c[2].favorite===true));
  byText('Favorites').emit('click');await flush();assert.equal(calls.at(-1)[2].favorites,true);
  favoriteButton().emit('click');await flush();assert.equal(favoriteButton()['aria-pressed'],'false');
  byText('Playlists').emit('click');await flush();
  const editor=host.find(e=>e.className==='suite-music-playlist-editor'),name=host.find(e=>e['aria-label']==='Playlist name');
  assert.equal(editor.hidden,true);
  assert.equal(byText('Mix · 1 tracks').parentNode.className,'suite-music-playlist-card');
  byText('New playlist').emit('click');assert.equal(editor.hidden,false);
  name.value='New mix';editor.emit('submit');await flush();
  assert.equal(editor.hidden,true);
  assert(calls.some(c=>c[0]==='edit'&&c[2].action==='createPlaylist'&&c[2].name==='New mix'&&c[3]['X-CSRF-Token']==='fixture'));
  byText('Rename').emit('click');assert.equal(name.value,'Mix');
  name.value='Renamed';editor.emit('submit');await flush();
  assert(calls.some(c=>c[0]==='edit'&&c[2].action==='renamePlaylist'&&c[2].playlistId==='opaque-list'&&c[2].name==='Renamed'));
  byText('Mix · 1 tracks').emit('click');await flush();
  byText('Add to playlist').emit('click');await flush();assert.equal(editor.hidden,false);
  assert(host.find(e=>e.textContent==='Add to playlist: Song'));
  editor.find(e=>e.tagName==='button'&&e.textContent==='Mix').emit('click');assert.equal(name.value,'Mix');
  editFail=true;editor.emit('submit');await flush();
  assert.equal(editor.hidden,false);assert(host.find(e=>e.className==='suite-music-edit-status').textContent.includes('offline'));
  editFail=false;editor.emit('submit');await flush();assert.equal(editor.hidden,true);
  assert(calls.some(c=>c[0]==='edit'&&c[2].action==='appendTrack'&&c[2].trackId==='9223372036854775807'&&c[2].name==='Mix'));
  byText('Add to playlist').emit('click');await flush();byText('Cancel').emit('click');assert.equal(editor.hidden,true);
  for(const [label,action] of [['Move up','moveUp'],['Move down','moveDown'],['Remove','removeTrack']]){
    byText(label).emit('click');await flush();assert(calls.some(c=>c[0]==='edit'&&c[2].action===action&&c[2].playlistId==='opaque-list'&&c[2].trackId==='9223372036854775807'));
  }
  byText('Playlists').emit('click');await flush();window.confirm=()=>true;
  byText('Delete').emit('click');await flush();assert(calls.some(c=>c[0]==='edit'&&c[2].action==='deletePlaylist'&&c[2].playlistId==='opaque-list'));
  byText('Update library').emit('click');await flush();
  assert(calls.some(c=>c[0]==='scan'&&c[2].action==='incremental'&&c[3]['X-CSRF-Token']==='fixture'));
  playback={...playback,scan:'running'};handlers.update({data:JSON.stringify({backendId:'local',changedDomains:['music']})});await flush();
  assert(host.find(e=>e.textContent==='Scan running'));
  byText('Cancel scan').emit('click');await flush();assert(calls.some(c=>c[0]==='scan'&&c[2].action==='cancel'));
  playback={...playback,scan:'cancelled'};handlers.update({data:JSON.stringify({backendId:'local',changedDomains:['music']})});await flush();
  assert(host.find(e=>e.textContent==='Scan cancelled'));
  byText('Full scan').emit('click');await flush();assert(calls.some(c=>c[0]==='scan'&&c[2].action==='full'));
  mounted.dispose();assert(source.closed);assert.equal(host.children.length,0);
  const before=calls.length;handlers.resync({});await flush();assert.equal(calls.length,before);
  const unsupported=window.VdrSuiteMusic.mount(host,{api,backendId:'local',locale:'en',providerFeatures:{scan:false,catalog:true}});await flush();
  assert.equal(byText('Update library'),null);byText('Tracks').emit('click');await flush();assert.equal(byText('Add to playlist'),null);assert.equal(byText('Queue'),null);assert.equal(byText('Lyrics'),null);unsupported.dispose();
  const noCatalog=window.VdrSuiteMusic.mount(host,{api,backendId:'local',locale:'en',providerFeatures:{nativeControl:true}});const noCatalogBefore=calls.length;await flush();assert.equal(byText('Albums'),null);assert.equal(byText('Tracks'),null);assert(calls.slice(noCatalogBefore).every(c=>c[0]==='state'));noCatalog.dispose();
  // Grouped genre views route through the existing native catalog and
  // preserve exact album identity when expanding an entire release.
  const genreCalls=[],artistPlaybackCalls=[];
  const genreApi={...api,getMusicCatalog:async(kind,o)=>{
    genreCalls.push([kind,{...o.query}]);
    return {items:kind==='artists'?[{title:'Jazz Artist',trackCount:3}]:kind==='albums'?[{title:o.query.offset?'Jazz Album 2':'Jazz Album',albumId:o.query.offset?'opaque-jazz-2':'opaque-jazz',albumArtist:'Jazz Artist',trackCount:4}]:[{title:o.query.albumId==='opaque-jazz-2'?'Second album song':o.query.offset?'Jazz Song 2':'Jazz Song',trackId:o.query.albumId==='opaque-jazz-2'?(o.query.offset?'45':'44'):(o.query.offset?'43':'42')}],more:(kind==='albums'&&!!o.query.artist||kind==='tracks'&&!!o.query.albumId)&&o.query.offset===0};
  }};
  const genreView=window.VdrSuiteMusic.mount(host,{api:genreApi,backendId:'local',locale:'en',providerFeatures:{catalog:true,groupGenre:true,filteredAlbums:true,albumIdentity:true,catalogPlay:true,albumPlay:true},browserOwner:{enabled:true,play:(...args)=>artistPlaybackCalls.push(args)}});
  await flush();genreView.openHome('genres',{title:'Jazz'},'browse');await flush();
  assert.equal(genreCalls.at(-1)[0],'albums');assert.equal(genreCalls.at(-1)[1].genre,'Jazz');
  const tabs=host.find(e=>e.className==='suite-music-controls suite-music-genre-tabs');
  tabs.find(e=>e.textContent==='Artists').emit('click');await flush();
  assert.equal(genreCalls.at(-1)[0],'artists');assert.equal(genreCalls.at(-1)[1].genre,'Jazz');
  const artistCard=byText('Jazz Artist · 3 tracks');assert.equal(artistCard.parentNode.className,'suite-music-artist-card');
  assert.equal(artistCard.find(e=>e.className==='suite-music-artist-avatar').textContent,'JA');
  artistCard.emit('click');await flush();
  assert(genreCalls.some(c=>c[0]==='albums'&&c[1].artist==='Jazz Artist'&&c[1].genre==='Jazz'));
  const artistHeader=host.find(e=>e.className==='suite-music-artist-header');
  assert.equal(artistHeader.hidden,false);assert(artistHeader.find(e=>e.textContent==='Jazz Artist'));
  assert(artistHeader.find(e=>e.textContent==='Jazz · 3 tracks'));
  assert(host.find(e=>e.textContent==='Discography'));assert.equal(byText('Artists')['aria-current'],'page');
  assert.equal(byText('Albums')['aria-current'],undefined);
  assert.equal(byText('Next page'),null);
  assert(genreCalls.some(c=>c[0]==='albums'&&c[1].offset===12&&c[1].artist==='Jazz Artist'&&c[1].genre==='Jazz'));assert.equal(artistHeader.hidden,false);
  assert(host.find(e=>e.className==='suite-music-artist-sidebar').contains(artistCard));
  assert.equal(artistCard['aria-current'],'true');
  assert(byText('Jazz Album 2 · Jazz Artist · 4 tracks'));
  assert.equal(artistHeader.find(e=>e.className==='suite-music-artist-album-count').textContent,'2 albums');
  assert.equal(artistCard.find(e=>e.className==='suite-music-artist-count').textContent,'3');
  assert.equal(byText('Jazz Album 2 · Jazz Artist · 4 tracks').find(e=>e.className==='suite-music-item-subtitle').textContent,'4 tracks');
  const artistCss=doc.head.find(e=>e.id==='suite-music-style').textContent;
  assert(artistCss.includes('minmax(min(100%,190px),1fr)'));
  assert(artistCss.includes('repeat(10,minmax(0,1fr))'));
  const artistTracks=host.find(e=>e.className==='suite-music-artist-tracks'),trackTable=artistTracks.find(e=>e.className==='suite-music-artist-track-table');
  const firstPreview=byText('Jazz Album · Jazz Artist · 4 tracks'),secondPreview=byText('Jazz Album 2 · Jazz Artist · 4 tracks');
  assert.equal(artistTracks.hidden,false);assert.equal(trackTable.children.length,2);
  assert(trackTable.find(e=>e.textContent==='Jazz Song'));
  assert(genreCalls.some(c=>c[0]==='tracks'&&c[1].albumId==='opaque-jazz'&&c[1].offset===12&&c[1].genre===undefined));
  secondPreview.emit('mouseenter');await flush();assert(trackTable.find(e=>e.textContent==='Second album song'));
  secondPreview.emit('click');await flush();assert.equal(secondPreview['aria-pressed'],'true');
  const pinnedReadCount=genreCalls.length;
  firstPreview.emit('mouseenter');await flush();assert.equal(genreCalls.length,pinnedReadCount);assert(trackTable.find(e=>e.textContent==='Second album song'));
  byText('Play track: Second album song').emit('click');assert.equal(artistPlaybackCalls.at(-1)[0],'tracks');assert.equal(artistPlaybackCalls.at(-1)[1].trackId,'44');
  byText('Play on TV: Second album song').emit('click');await flush();assert(calls.some(c=>c[0]==='play'&&c[2].trackId==='44'));
  firstPreview.emit('click');await flush();assert.equal(firstPreview['aria-pressed'],'true');assert.equal(secondPreview['aria-pressed'],'false');assert(trackTable.find(e=>e.textContent==='Jazz Song'));
  assert.equal(artistHeader.hidden,false);
  byText('Unlock preview').emit('click');assert.equal(firstPreview['aria-pressed'],'false');
  secondPreview.emit('mouseenter');await flush();assert(trackTable.find(e=>e.textContent==='Second album song'));
  genreView.openHome('albums',{title:'Jazz Album',albumId:'opaque-jazz',albumArtist:'Jazz Artist',trackCount:4},'browse');await flush();
  assert.equal(genreCalls.at(-1)[1].albumId,'opaque-jazz');assert.equal(genreCalls.at(-1)[1].genre,undefined);
  assert.equal(artistHeader.hidden,true);assert.equal(artistTracks.hidden,true);
  assert.equal(host.find(e=>e.className==='suite-music-track-position').textContent,'1');
  byText('Next page').emit('click');await flush();
  assert.equal(genreCalls.at(-1)[1].offset,12);assert.equal(genreCalls.at(-1)[1].albumId,'opaque-jazz');
  assert.equal(host.find(e=>e.className==='suite-music-track-position').textContent,'13');
  assert.equal(host.find(e=>e.className==='suite-music-track-position').title,'List position');
  assert.equal(host.find(e=>e.className==='suite-music-track-duration').textContent,'—');
  byText('Back').emit('click');await flush();assert.equal(artistHeader.hidden,false);
  assert(genreCalls.some(c=>c[0]==='albums'&&c[1].offset===12&&c[1].artist==='Jazz Artist'));
  tabs.find(e=>e.textContent==='Tracks').emit('click');await flush();
  assert.equal(genreCalls.at(-1)[1].genre,'Jazz');assert.equal(artistHeader.hidden,true);
  byText('Artists').emit('click');await flush();assert.equal(genreCalls.at(-1)[1].genre,undefined);
  byText('Jazz Artist · 3 tracks').emit('click');await flush();
  assert(genreCalls.some(c=>c[0]==='albums'&&c[1].artist==='Jazz Artist'&&c[1].genre===undefined));
  assert.equal(artistHeader.hidden,false);assert(artistHeader.find(e=>e.textContent==='3 tracks'));
  byText('Back').emit('click');await flush();assert.equal(artistHeader.hidden,true);
  genreView.dispose();
  // A slow prior album result cannot overwrite the more recent pinned choice.
  let finishOld,oldRequests=0;
  const raceApi={...api,getMusicCatalog:async(kind,o)=>{
    if(kind==='artists')return {items:[{title:'Race Artist',trackCount:2}],more:false};
    if(kind==='albums')return {items:[{title:'Slow',albumId:'slow',trackCount:1},{title:'Fast',albumId:'fast',trackCount:1}],more:false};
    if(kind==='tracks'&&o.query.albumId==='slow'){++oldRequests;return new Promise(resolve=>{finishOld=resolve;});}
    return {items:[{title:'Fast result',trackId:'22'}],more:false};
  }};
  const raceView=window.VdrSuiteMusic.mount(host,{api:raceApi,backendId:'local',locale:'en',providerFeatures:{catalog:true,filteredAlbums:true,albumIdentity:true}});
  await flush();byText('Artists').emit('click');await flush();byText('Race Artist · 2 tracks').emit('click');await flush();
  assert.equal(oldRequests,1);assert(finishOld);
  const raceTable=host.find(e=>e.className==='suite-music-artist-track-table');
  byText('Fast · 1 tracks').emit('click');assert.equal(raceTable.children.length,0);
  finishOld({items:[{title:'Stale result',trackId:'11'}],more:false});await flush();
  assert(raceTable.find(e=>e.textContent==='Fast result'));assert.equal(raceTable.find(e=>e.textContent==='Stale result'),null);
  assert.equal(byText('Fast · 1 tracks')['aria-pressed'],'true');
  assert(artistCss.includes('.suite-music[data-music-view=lyrics] .suite-music-rows'));
  assert(artistCss.includes('.suite-music[data-artist-split=true] .suite-music-rows'));
  raceView.dispose();
  // Library artwork uses the existing serialized native lane without issuing
  // requests for unobserved albums; unchanged pages keep the card elements.
  const libraryObservers=[];
  window.IntersectionObserver=class {constructor(cb){this.cb=cb;this.targets=[];libraryObservers.push(this);}observe(e){this.targets.push(e);}unobserve(e){this.targets=this.targets.filter(t=>t!==e);}disconnect(){this.targets=[];}};
  let libraryEvents={};
  const librarySource={addEventListener(k,f){libraryEvents[k]=f;},close(){}};
  const libraryApi={...api,getMusicCatalog:async(kind)=>kind==='albums'?{items:[
    {title:'First',albumId:'first',artworkTrackId:'51'},{title:'Second',albumId:'second',artworkTrackId:'52'},{title:'Third',albumId:'third',artworkTrackId:'53'}],more:false}:{items:[],more:false}};
  const library=window.VdrSuiteMusic.mount(host,{api:libraryApi,backendId:'local',locale:'en',providerFeatures:{catalog:true,artwork:true,albumIdentity:true},createSource:()=>librarySource});
  await flush();const libraryObserver=libraryObservers[0];assert.equal(libraryObserver.targets.length,3);
  const frames=[...libraryObserver.targets],covers=frames.map(frame=>frame.find(e=>e.tagName==='img'));
  assert(covers.every(img=>img.src===undefined),'no hidden album artwork requests');
  libraryObserver.cb(frames.slice(0,2).map(target=>({target,isIntersecting:true})));
  await flush();assert.equal(covers[0].src,'/art/51');assert.equal(covers[1].src,undefined);
  covers[0].emit('load');await flush();assert.equal(covers[1].src,'/art/52');
  libraryEvents.resync({});await flush();
  assert(host.contains(frames[0]),'same catalog page retains mounted album cards');
  libraryObserver.cb([{target:frames[2],isIntersecting:true}]);await flush();
  byText('Tracks').emit('click');await flush();
  covers[1].emit('load');await flush();
  assert.equal(covers[2].src,undefined,'navigation drops queued stale album cover');
  library.dispose();delete window.IntersectionObserver;
  // Top-level albums append native pages without replacing prior cards.
  const scrollObservers=[],scrollCalls=[];
  window.IntersectionObserver=class {constructor(cb){this.cb=cb;this.targets=[];scrollObservers.push(this);}observe(e){this.targets.push(e);}unobserve(e){this.targets=this.targets.filter(t=>t!==e);}disconnect(){this.targets=[];}};
  const allAlbums=Array.from({length:29},(_,i)=>({title:'Album '+String(i).padStart(2,'0'),albumId:'id'+i,albumArtist:i<12?'Zulu':'Alpha',trackCount:i+1}));
  const scrollApi={...api,getMusicCatalog:async(kind,o)=>{scrollCalls.push([kind,o.query.offset,o.query.limit]);return {items:kind==='albums'?allAlbums.slice(o.query.offset,o.query.offset+12):[],more:kind==='albums'&&o.query.offset+12<allAlbums.length};}};
  const scrollView=window.VdrSuiteMusic.mount(host,{api:scrollApi,backendId:'local',locale:'en',providerFeatures:{catalog:true,albumIdentity:true}});
  await flush();const grid=host.find(e=>e.className==='suite-music-rows'),sentinel=host.find(e=>e.className==='suite-music-catalog-more'),firstAlbum=grid.children[0];
  assert.equal(grid.children.length,12);assert.equal(byText('Next page'),null);
  const scrollNext=()=>scrollObservers.find(o=>o.targets.includes(sentinel)).cb([{target:sentinel,isIntersecting:true}]);
  scrollNext();await flush();assert.equal(grid.children.length,24);assert.equal(grid.children[0],firstAlbum);
  scrollNext();await flush();assert.equal(grid.children.length,29);
  assert.deepEqual(scrollCalls.map(c=>c[1]),[0,12,24]);
  const sort=host.find(e=>e['aria-label']==='Sort albums');
  sort.value='artistAsc';sort.emit('change');await flush();
  assert.equal(grid.children.length,29);assert(grid.children[0].find(e=>e['aria-label']==='Album 12 · Alpha · 13 tracks'));
  assert(grid.children.at(-1).find(e=>e['aria-label']==='Album 11 · Zulu · 12 tracks'));
  sort.value='countDesc';sort.emit('change');await flush();
  assert(grid.children[0].find(e=>e['aria-label']==='Album 28 · Alpha · 29 tracks'));
  assert(scrollCalls.every(c=>c[2]===12));
  const firstSorted=grid.children[0],beforeViewSwitch=scrollCalls.length;
  byText('List view').emit('click');assert.equal(grid.dataset.albumPresentation,'list');assert.equal(byText('List view')['aria-pressed'],'true');
  byText('Grid view').emit('click');assert.equal(grid.dataset.albumPresentation,'grid');assert.equal(byText('Grid view')['aria-pressed'],'true');
  assert.equal(firstSorted,grid.children[0]);assert.equal(scrollCalls.length,beforeViewSwitch);
  scrollView.dispose();assert(scrollObservers.every(o=>o.targets.length===0));delete window.IntersectionObserver;
  const collectionCalls=[],artistItems=Array.from({length:26},(_,i)=>({title:'Artist '+i,trackCount:i+1})),genreItems=Array.from({length:25},(_,i)=>({title:i===0?'Rock':i===1?'Jazz':'Genre '+i,trackCount:i+1}));
  const collectionApi={...api,getMusicCatalog:async(kind,o)=>{collectionCalls.push([kind,o.query.offset,o.query.limit]);const items=kind==='artists'?artistItems:kind==='genres'?genreItems:kind==='albums'?[{title:'Selected album',albumId:'selected',albumArtist:o.query.artist,trackCount:3}]:[{title:'Track',trackId:'42',artist:'Artist 0',album:'Selected album',year:1994,durationMs:60000}];return {items:items.slice(o.query.offset,o.query.offset+12),more:o.query.offset+12<items.length};}};
  const collection=window.VdrSuiteMusic.mount(host,{api:collectionApi,backendId:'local',locale:'en',providerFeatures:{catalog:true,filteredAlbums:true,groupGenre:true,albumIdentity:true}});
  await flush();byText('Artists').emit('click');await flush();
  const artistList=host.find(e=>e.className==='suite-music-artist-list');
  assert.equal(artistList.children.length,26);assert.equal(byText('Next page'),null);
  const artistFilter=host.find(e=>e.className==='suite-music-artist-filter');
  artistFilter.value='Artist 25';artistFilter.emit('input');assert.equal(artistList.children[0].hidden,true);assert.equal(artistList.children[25].hidden,false);
  byText('Artist 25 · 26 tracks').emit('click');await flush();assert.equal(artistList.children.length,26);assert(byText('Selected album · Artist 25 · 3 tracks'));assert.equal(host.find(e=>e.className==='suite-music-artist-tracks').hidden,false);assert(host.find(e=>e.className==='suite-music-artist-track-table').find(e=>e.textContent==='Track'));
  byText('Genres').emit('click');await flush();
  const genreGrid=host.find(e=>e.className==='suite-music-rows');assert.equal(genreGrid.children.length,25);assert.equal(genreGrid.dataset.layout,'genres');assert.equal(byText('Next page'),null);
  const image0=genreGrid.children[0].find(e=>e.className==='suite-music-genre-image'),image1=genreGrid.children[1].find(e=>e.className==='suite-music-genre-image');
  assert.equal(image0.src,'/channel-logos/vdr-suite-brand/music-genre-rock.svg');
  assert.equal(image1.src,'/channel-logos/vdr-suite-brand/music-genre-jazz.svg');
  assert.equal(genreGrid.children[2].find(e=>e.className==='suite-music-genre-image').src,'/channel-logos/vdr-suite-brand/music-genre-generic.svg');
  byText('Rock · 1 tracks').emit('click');await flush();assert.equal(collectionCalls.at(-1)[0],'albums');
  byText('Tracks').emit('click');await flush();assert.equal(host.find(e=>e.className==='suite-music-track-columns').hidden,false);
  assert.equal(host.find(e=>e.dataset.col==='year').textContent,'1994');assert.equal(host.find(e=>e.dataset.col==='duration').textContent,'1:00');
  assert(collectionCalls.every(c=>c[2]===12));collection.dispose();
  // Bounded optional Home rails and exact navigation identity, with
  // library revision invalidation rather than replaying every catalog read.
  const home=doc.createElement('section'),homeCalls=[],homeOpens=[],homeEvents={};
  let homeRevision='1',homeOffline=false,homePlaybackReads=0;
  const homeSource={closed:false,addEventListener(k,f){homeEvents[k]=f;},close(){this.closed=true;}};
  const homeApi={...api,getMusicPlayback:async()=>{++homePlaybackReads;return {playback:{libraryRevision:homeRevision}};},
    getMusicCatalog:async(kind,o)=>{homeCalls.push([kind,o.backendId,{...o.query}]);if(homeOffline)throw Error('offline');
      return {items:kind==='albums'?[{title:'Discovery',albumId:'sample-id',albumArtist:'Artist',artworkTrackId:'99',trackCount:4}]:kind==='genres'?[{title:'Jazz',trackCount:4}]:kind==='playlists'?[{title:'Mix',playlistId:'12'}]:[{title:'Favorite',trackId:'42'}]};}};
  const homeView=window.VdrSuiteMusic.mountHome(home,{api:homeApi,backendId:'local',locale:'en',providerFeatures:{catalog:true,catalogPlay:true,independentAudio:true,artwork:true},createSource:()=>homeSource,open:(...args)=>homeOpens.push(args)});
  await flush();assert.equal(home.hidden,false);assert.equal(homeCalls.length,3);
  assert(home.children[0].children.filter(e=>e.tagName==='section').every(e=>!e.detachments),
    'progressive Home rail population must not detach previously mounted rails');
  assert(homeCalls.every(c=>c[1]==='local'&&c[2].limit===12));
  assert.equal(homeCalls[1][2].favorites,true);
  const genre=home.find(e=>e.tagName==='span'&&e.textContent==='Jazz');
  assert.equal(genre.parentNode.find(e=>e.tagName==='img').src,'/channel-logos/vdr-suite-brand/music-genre-jazz.svg');
  genre.parentNode.emit('click');
  assert.equal(homeOpens[0][0],'genres');assert.equal(homeOpens[0][1].title,'Jazz');
  const actionHome=home.find(e=>e.textContent==='▶ Play');actionHome.emit('click');
  const targetHome=home.find(e=>e.textContent==='Here');assert(targetHome&&!targetHome.parentNode.hidden);
  targetHome.emit('click');assert.equal(homeOpens[1][2],'local');assert(targetHome.parentNode.hidden);
  const homeBeforePlayback=homePlaybackReads;
  homeEvents.update({data:JSON.stringify({backendId:'local',changedDomains:['music','musicPlayback']})});
  await flush();assert.equal(homePlaybackReads,homeBeforePlayback);assert.equal(homeCalls.length,3);
  homeEvents.update({data:JSON.stringify({backendId:'local',changedDomains:['music']})});await flush();assert.equal(homeCalls.length,3);
  assert.equal(homePlaybackReads,homeBeforePlayback+1);
  homeEvents.update({data:JSON.stringify({backendId:'local',changedDomains:['music','musicPlayback','musicCatalog']})});
  await flush();assert.equal(homeCalls.length,6,'catalog marker wins even with unchanged revision after reconnect');
  homeRevision='2';homeOffline=true;homeEvents.update({data:JSON.stringify({backendId:'local',changedDomains:['music']})});await flush();
  assert(home.find(e=>e.textContent==='Jazz'),'retain previous rails on transient failure');
  homeView.dispose();assert(homeSource.closed);assert(home.hidden);assert.equal(home.children.length,0);
  // Optional Home content must not query the native provider before it
  // approaches the viewport; offscreen SSE updates remain coalesced.
  let visibility,disconnected=false,reads=0,visibleRevision='1';
  window.IntersectionObserver=class {constructor(cb){visibility=cb;}observe(){}disconnect(){disconnected=true;}};
  const deferredHome=window.VdrSuiteMusic.mountHome(home,{api:{...homeApi,
    getMusicPlayback:async()=>{++reads;return {playback:{libraryRevision:visibleRevision}};}},
    backendId:'local',locale:'en',providerFeatures:{catalog:true},createSource:()=>homeSource,open() {}});
  await flush();assert.equal(reads,0);assert.equal(home.hidden,false);
  assert(home.find(e=>e.className==='suite-music-home-status'&&!e.hidden));
  homeEvents.update({data:JSON.stringify({backendId:'local',changedDomains:['music']})});await flush();assert.equal(reads,0);
  homeOffline=false;visibility([{target:home,isIntersecting:true}]);await flush();assert.equal(reads,1);
  assert(home.find(e=>e.textContent==='Jazz'));assert(home.find(e=>e.className==='suite-music-home-status').hidden);
  visibility([{target:home,isIntersecting:false}]);visibleRevision='2';
  homeEvents.update({data:JSON.stringify({backendId:'local',changedDomains:['music']})});await flush();assert.equal(reads,1);
  visibility([{target:home,isIntersecting:true}]);await flush();assert.equal(reads,2);
  deferredHome.dispose();assert(disconnected);delete window.IntersectionObserver;
  // Native artwork admits one request; visible cards must not burst src assignments.
  const observers=[];
  window.IntersectionObserver=class {constructor(cb){this.cb=cb;this.targets=[];observers.push(this);}observe(e){this.targets.push(e);}unobserve(e){this.targets=this.targets.filter(t=>t!==e);}disconnect(){this.targets=[];}};
  const artworkView=window.VdrSuiteMusic.mountHome(home,{api:{...homeApi,getMusicCatalog:async(kind,o)=>kind==='albums'?{items:[{title:'One',albumId:'one',artworkTrackId:'1'},{title:'Two',albumId:'two',artworkTrackId:'2'}]}:homeApi.getMusicCatalog(kind,o)},backendId:'local',locale:'en',providerFeatures:{catalog:true,randomAlbums:true,albumIdentity:true,artwork:true},open(){}});
  observers[0].cb([{target:home,isIntersecting:true}]);await flush();
  const cards=observers[1].targets.slice(0,2);assert.equal(cards.length,2);
  const images=cards.map(card=>card.find(e=>e.tagName==='img'));
  assert(images.every(img=>!img.src));
  observers[1].cb(cards.map(target=>({target,isIntersecting:true})));await flush();
  assert(images[0].src&&!images[1].src);
  images[0].emit('load');await flush();assert(images[1].src);
  images[1].emit('load');await flush();artworkView.dispose();delete window.IntersectionObserver;
  // Three history cards for one exact release share a single visible
  // artwork group. A second release with the same display title must not
  // share that group; no playback identity is rewritten.
  observers.length=0;
  window.IntersectionObserver=class {constructor(cb){this.cb=cb;this.targets=[];observers.push(this);}observe(e){this.targets.push(e);}unobserve(e){this.targets=this.targets.filter(t=>t!==e);}disconnect(){this.targets=[];}};
  const sharedOpens=[];
  const sharedHistory=window.VdrSuiteMusic.mountHome(home,{
    api:{...homeApi,getMusicHistory:async()=>({playbackMode:'local',items:[
      {trackId:'42',title:'First song',album:'Release',albumId:'release-a'},
      {trackId:'43',title:'Second song',album:'Release',albumId:'release-a'},
      {trackId:'44',title:'Different source',album:'Release',albumId:'release-b'}]})},
    backendId:'local',locale:'en',providerFeatures:{catalog:true,artwork:true,recentlyListened:true,independentAudio:true},
    open:(...args)=>sharedOpens.push(args)});
  observers[0].cb([{target:home,isIntersecting:true}]);await flush();
  const firstSong=home.find(e=>e.tagName==='span'&&e.textContent==='First song').parentNode;
  const secondSong=home.find(e=>e.tagName==='span'&&e.textContent==='Second song').parentNode;
  const albumCard=home.find(e=>e.tagName==='span'&&e.textContent==='Release').parentNode;
  const otherSong=home.find(e=>e.tagName==='span'&&e.textContent==='Different source').parentNode;
  const sharedCards=[firstSong,albumCard,secondSong,otherSong];
  const sharedImages=sharedCards.map(card=>card.find(e=>e.tagName==='img'));
  observers[1].cb(sharedCards.map(target=>({target,isIntersecting:true})));await flush();
  assert.deepEqual(sharedImages.map(img=>img.src),['/art/42','/art/42','/art/42',undefined]);
  sharedImages.slice(0,3).forEach(img=>img.emit('load'));await flush();
  assert.equal(sharedImages[3].src,'/art/44');sharedImages[3].emit('load');await flush();
  secondSong.emit('click');assert.equal(sharedOpens.at(-1)[1].trackId,'43');
  sharedHistory.dispose();delete window.IntersectionObserver;
  // The new worker owns native admission. Independent cache lookups must
  // begin immediately even if an earlier cold image has not loaded.
  observers.length=0;
  window.IntersectionObserver=class {constructor(cb){this.cb=cb;this.targets=[];observers.push(this);}observe(e){this.targets.push(e);}unobserve(e){this.targets=this.targets.filter(t=>t!==e);}disconnect(){this.targets=[];}};
  window.setTimeout=setTimeout;window.clearTimeout=clearTimeout;
  window.MessageChannel=class {
    constructor(){this.port1={close(){}};this.port2={reply:data=>this.port1.onmessage({data})};}
  };
  window.navigator={serviceWorker:{controller:{postMessage(message,ports){
    assert.equal(message.type,'vdr-suite-music-artwork-lane');
    ports[0].reply({schema:1,nativeNetworkSerialized:true});
  }}}};
  const parallelHome=window.VdrSuiteMusic.mountHome(home,{
    api:{...homeApi,getMusicCatalog:async(kind,o)=>kind==='albums'?
      {items:[{title:'Cold',albumId:'cold',artworkTrackId:'1'},{title:'Warm',albumId:'warm',artworkTrackId:'2'}]}:
      homeApi.getMusicCatalog(kind,o)},
    backendId:'local',locale:'en',providerFeatures:{catalog:true,randomAlbums:true,albumIdentity:true,artwork:true},open(){}});
  observers[0].cb([{target:home,isIntersecting:true}]);await flush();
  const parallelCards=observers[1].targets.slice(0,2);
  const parallelImages=parallelCards.map(card=>card.find(e=>e.tagName==='img'));
  observers[1].cb(parallelCards.map(target=>({target,isIntersecting:true})));await flush();
  assert.deepEqual(parallelImages.map(img=>img.src),['/art/1','/art/2']);
  parallelImages.forEach(img=>img.emit('load'));await flush();parallelHome.dispose();
  delete window.navigator;delete window.MessageChannel;delete window.setTimeout;delete window.clearTimeout;delete window.IntersectionObserver;
  homeOffline=false;const sampleState={items:null,revision:null};
  const sampleOptions={api:homeApi,backendId:'local',locale:'en',providerFeatures:{catalog:true,randomAlbums:true,albumIdentity:true,artwork:true},sampleState,open:(...args)=>homeOpens.push(args)};
  const sampleView=window.VdrSuiteMusic.mountHome(home,sampleOptions);await flush();
  const sampleCalls=()=>homeCalls.filter(c=>c[0]==='albums'&&c[2].sample===true);
  assert.equal(sampleCalls().length,1);assert.equal(sampleCalls()[0][2].limit,9);
  home.find(e=>e.tagName==='span'&&e.textContent==='Discovery').parentNode.emit('click');
  assert.equal(homeOpens.at(-1)[1].albumId,'sample-id');
  sampleView.dispose();const remount=window.VdrSuiteMusic.mountHome(home,sampleOptions);
  assert(home.find(e=>e.textContent==='Jazz'),'cached genre rail is immediately present on remount');await flush();
  assert.equal(sampleCalls().length,1);assert(home.find(e=>e.textContent==='Discovery'));remount.dispose();
  const historyCalls=[];
  const historyView=window.VdrSuiteMusic.mountHome(home,{...sampleOptions,providerFeatures:{...sampleOptions.providerFeatures,recentlyListened:true,independentAudio:true},api:{...homeApi,getMusicHistory:async o=>{historyCalls.push(o);return {playbackMode:'local',items:[{trackId:'42',title:'Heard song',artist:'Artist',album:'Heard album',albumId:'opaque-heard'},{trackId:'43',title:'Other song',album:'Heard album',albumId:'opaque-heard'}]};}}});
  await flush();assert.equal(historyCalls.length,1);assert.equal(historyCalls[0].query.limit,9);
  home.find(e=>e.tagName==='span'&&e.textContent==='Heard song').parentNode.emit('click');
  assert.equal(homeOpens.at(-1)[0],'tracks');assert.equal(homeOpens.at(-1)[1].trackId,'42');assert.equal(homeOpens.at(-1)[2],'local');
  home.find(e=>e.tagName==='span'&&e.textContent==='Heard album').parentNode.emit('click');assert.equal(homeOpens.at(-1)[1].albumId,'opaque-heard');
  historyView.refreshHistory();await flush();assert.equal(historyCalls.length,2);historyView.dispose();
  // Exercise the real administrator card, including exact revision and CSRF.
  const settingsHost=doc.createElement('section'), requests=[],notifications=[];
  doc.documentElement={lang:'en'};
  let intent={backendId:'local',revision:4,desiredEnabled:false,installationState:'present'};
  window.document=doc;window.CustomEvent=class {constructor(type,init){this.type=type;this.detail=init.detail;}};
  window.dispatchEvent=e=>notifications.push(e);
  window.VdrSuiteBrowserSession={restore:async()=>{},csrfHeaders:()=>({'X-CSRF-Token':'fixture'})};
  window.fetch=async(url,init)=>{
    requests.push({url,init});
    if(init.method==='POST') {assert.equal(url,'/api/v1/addons/music/activation');assert.equal(init.headers['X-CSRF-Token'],'fixture');
      const body=JSON.parse(init.body);assert.equal(body.expectedRevision,4);assert.equal(body.backendId,'local');
      intent={...intent,desiredEnabled:body.desiredEnabled,revision:5};
    }else assert.equal(url,'/api/v1/addons/music/activation?backendId=local');
    return {ok:true,status:200,text:async()=>JSON.stringify(intent)};
  };
  vm.runInNewContext(fs.readFileSync('web/frontend/settings-addons.js','utf8'),{window});
  const card=window.VdrSuiteAddonSettings.renderMusic(settingsHost,'local');await flush();
  assert.equal(card.hidden,false);card.find(e=>e.tagName==='button').emit('click');await flush();
  assert.equal(requests.length,2);assert.equal(intent.desiredEnabled,true);
  assert.equal(notifications[0].type,'vdr-suite:music-activation-changed');
  assert.equal(notifications[0].detail.backendId,'local');
  // Exercise the real shell functions, not a second composition implementation.
  const app=fs.readFileSync('web/frontend/app.js','utf8');
  const shellHtml=fs.readFileSync('web/frontend/index.html','utf8');
  assert(shellHtml.includes('data-queue-open="true"][data-options-open="false"][data-now-playing="false"] .suite-music-queue-panel { position:fixed;'));
  assert(shellHtml.includes('data-now-playing="true"] .suite-music-browser-cover'));
  assert(shellHtml.includes('data-now-playing="false"] .suite-music-browser > .suite-music-buffer-controls { grid-column:3; grid-row:1; }'));
  assert(shellHtml.includes('data-now-playing="true"] .suite-music-browser > .suite-music-buffer-controls { grid-column:2; grid-row:4; }'));
  assert(shellHtml.includes('padding-right:calc(clamp(18rem,25vw,24rem) + 2rem)'));
  assert(shellHtml.includes('@media(min-width:1050px) and (min-height:520px)'));
  assert(shellHtml.includes('padding-bottom:env(safe-area-inset-bottom,0px)'));
  const libraryCss=doc.head.find(e=>e.tagName==='style'&&e.textContent.includes('container-name:music-library'));
  assert(libraryCss);assert(libraryCss.textContent.includes('@container music-library (max-width:420px)'));
  assert(libraryCss.textContent.includes('grid-template-columns:repeat(2,minmax(0,1fr))'));
  function extract(from,to){const a=app.indexOf(from),b=app.indexOf(to,a);assert(a>=0&&b>a);return app.slice(a,b);}
  const tab={hidden:true,disabled:true}, shellSource={closed:false,addEventListener(){},close(){this.closed=true;}};
  let capability=()=>Promise.resolve({enabled:true,providerFeatures:{scan:true,catalog:true,catalogEdit:true,nativeControl:true,artwork:true,catalogPlay:true,albumIdentity:true,albumPlay:true,filteredAlbums:true,queue:true,lyrics:true}});
  const localCalls=[],created=[];
  let delayedCreate=null;
  const shellApi={...api,getMusicCapabilities:()=>capability(),
    createMusicSession:async(o,id)=>{localCalls.push(['create',id,o.headers]);const session={id:'ms_'+String(created.length+1).padStart(32,'0'),trackId:id};created.push(session);if(delayedCreate)await delayedCreate;return {mediaSession:session};},
    stopMusicSession:async(o,id)=>localCalls.push(['stop',id,o.keepalive]),
    markMusicHeard:async(o,id)=>localCalls.push(['heard',id,o.backendId]),
    musicAudioUrl:session=>'/audio/'+session.id};
  const baseCapability=capability;
  capability=async()=>{const value=await baseCapability();value.providerFeatures.independentAudio=true;value.providerFeatures.recentlyListened=true;return value;};
  const shellWindow={...window,location:{origin:'https://suite.invalid'},VdrSuitePublicUrl:{basePath:'/vdr-suite'},
    VdrSuitePublicV1Client:{createClient:options=>{assert.equal(options.baseUrl,'https://suite.invalid/vdr-suite');return shellApi;}},
    VdrSuiteClientApi:{createClientLiveUpdateSource:()=>shellSource}};
  const persistentHost=doc.createElement('section');extraHost=persistentHost;
  const ctx={window:shellWindow,document:{documentElement:{lang:'en'},querySelector:s=>s.includes('data-home-zone')?null:s.includes('data-music-playback-host')?persistentHost:tab,querySelectorAll:()=>[]},
    weatherOwner:null,selectedBackendId:'local',selectedModule:'overview',selectedBackend:{id:'local'},currentSnapshot:{},
    browserSessionFrontendActive:true,detailDataElement:host,
    placeMediaImportTab(){},placeImageGalleryTab(){},closeHomeHevcStream(){},clearImageGalleryHome(){},
    renderMediaToolsHomeShortcut(){},shouldPublishHomeResume(){return false;},disposeImageGallery(){},mediaImportModule(){return null;}};
  vm.createContext(ctx);
  vm.runInContext(extract('const musicTab =','let imageGalleryMount =')+
    extract('function renderSelectedModule(data) {',"  if (selectedModule === 'image-gallery') {")+'}\n'+
    extract('function selectModule(moduleName)','function markSelected(backendId)'),ctx);
  ctx.refreshMusicVisibility('local');await flush();assert.equal(tab.hidden,false);
  ctx.selectModule('music');await flush();assert.equal(ctx.selectedModule,'music');
  assert(byText('Album · Artist · 2 tracks'),'production selection mounts actual Music view');
  assert.equal(persistentHost.hidden,true,'idle local player must not cover the music library');
  const nativeView=host.find(e=>e.className==='suite-music-player');assert(nativeView.hidden);
  byText('TV player').emit('click');await flush();assert(!nativeView.hidden);
  byText('Close TV player').emit('click');await flush();assert(nativeView.hidden);
  const rowActions=host.find(e=>e.className==='suite-music-row-actions');assert(rowActions&&rowActions.tagName==='details'&&!rowActions.open);
  const shellBefore=calls.length;byText('Album · Artist · 2 tracks').emit('click');await flush();
  assert(calls.slice(shellBefore).some(c=>c[0]==='tracks'&&c[2].albumId==='opaque'));
  const nativeBefore=calls.filter(c=>c[0]==='play'||c[0]==='control').length;
  byText('Play here').emit('click');await flush();await flush();
  const audio=persistentHost.find(e=>e.tagName==='audio');assert(audio && !audio.paused);
  assert.equal(host.find(e=>e.tagName==='audio'),null,'no second music-view audio element');
  assert.equal(audio.src,'/audio/'+created[0].id);
  assert(localCalls.some(c=>c[0]==='heard'&&c[1]===created[0].id&&c[2]==='local'));
  audio.emit('playing');await flush();assert.equal(localCalls.filter(c=>c[0]==='heard'&&c[1]===created[0].id).length,1);
  const localCover=persistentHost.find(e=>e.className==='suite-music-cover suite-music-browser-cover');
  assert.equal(localCover.src,'/art/9223372036854775807');assert.equal(localCover.hidden,false);
  const nowToggle=byText('Open now playing');
  const beforeImmersive=localCalls.length,beforeImmersiveReads=calls.length;
  assert.equal(persistentHost.dataset.nowPlaying,'false');
  nowToggle.emit('click');assert.equal(persistentHost.dataset.nowPlaying,'true');
  assert.equal(nowToggle['aria-expanded'],'true');
  const nowBack=byText('‹ Miniplayer');assert.equal(nowBack.hidden,false);assert.equal(doc.activeElement,nowBack);
  assert.equal(persistentHost.find(e=>e.tagName==='audio'),audio);
  assert.equal(persistentHost.find(e=>e.className==='suite-music-cover suite-music-browser-cover'),localCover);
  localCover.emit('error');assert.equal(localCover.hidden,true);
  assert.equal(persistentHost.find(e=>e.className==='suite-music-now-playing-placeholder').hidden,false);
  assert.equal(persistentHost.find(e=>e.className==='suite-music-local-lyrics-notice').hidden,false);
  persistentHost.find(e=>e.className==='suite-music-browser').emit('keydown',{key:'Escape'});
  assert.equal(persistentHost.dataset.nowPlaying,'false');assert.equal(doc.activeElement,nowToggle);
  nowToggle.emit('click');nowBack.emit('click');assert.equal(persistentHost.dataset.nowPlaying,'false');
  assert.equal(localCalls.length,beforeImmersive);assert.equal(calls.length,beforeImmersiveReads);
  assert.equal(audio.src,'/audio/'+created[0].id);assert.equal(audio.paused,false);
  const placeholder=persistentHost.find(e=>e.className==='suite-music-now-playing-placeholder');
  assert.equal(placeholder.hidden,false,'missing artwork retains compact cover slot');
  placeholder.emit('click');assert.equal(persistentHost.dataset.nowPlaying,'true');
  nowBack.emit('click');assert.equal(persistentHost.dataset.nowPlaying,'false');
  assert.equal(localCalls.length,beforeImmersive);assert.equal(calls.length,beforeImmersiveReads);
  assert.equal(audio['aria-label'],'Local audio playback');
  assert.equal(persistentHost.find(e=>e.tagName==='h3').textContent,'Song');
  byText('Shuffle local').emit('click');assert.equal(byText('Shuffle local')['aria-pressed'],'true');
  assert.equal(localCalls[0][1],'9223372036854775807');
  assert.equal(localCalls[0][2]['X-CSRF-Token'],'fixture');
  byText('Queue here').emit('click');await flush();
  const queuePanel=persistentHost.find(e=>e.className==='suite-music-queue-panel');
  const queueToggle=byText('Local queue');
  assert.equal(queuePanel.hidden,true);assert.equal(queueToggle['aria-expanded'],'false');
  const beforeQueueView=localCalls.length;
  queueToggle.emit('click');assert.equal(queuePanel.hidden,false);assert.equal(queueToggle['aria-expanded'],'true');
  assert.equal(queueToggle['aria-controls'],queuePanel.id);
  const localRows=queuePanel.find(e=>e.className==='suite-music-browser-queue');
  assert.equal(localRows.children.length,2);
  assert.equal(localRows.children[0]['aria-current'],'true');assert.equal(localRows.children[1]['aria-current'],'false');
  assert.equal(localRows.children[0].find(e=>e.className==='suite-music-queue-duration').textContent,'3:03');
  for(let i=0;i<11;i++){byText('Queue here').emit('click');await flush();}
  assert.equal(localRows.children.length,12);
  queuePanel.find(e=>e.tagName==='button'&&e.textContent==='Next').emit('click');
  assert.equal(localRows.children.length,1);assert.equal(localRows.children[0].dataset.queueIndex,'12');
  queuePanel.find(e=>e.tagName==='button'&&e.textContent==='Previous').emit('click');
  assert.equal(localRows.children.length,12);assert.equal(localCalls.length,beforeQueueView,'queue browsing and enqueue do not change playback session');
  queuePanel.find(e=>e['aria-label']==='Close queue').emit('click');assert.equal(queuePanel.hidden,true);
  assert.equal(doc.activeElement,queueToggle);assert.equal(audio.src,'/audio/'+created[0].id);
  queueToggle.emit('click');
  localRows.children[1].emit('click');await flush();await flush();
  assert.equal(localRows.children[1]['aria-current'],'true');
  assert(localCalls.some(c=>c[0]==='stop'&&c[1]===created[0].id));
  assert.equal(audio.src,'/audio/'+created[1].id);
  byText('Stop local').emit('click');await flush();await flush();
  assert(audio.paused && audio.src===undefined);
  assert.equal(localCover.hidden,true);assert.equal(localCover.src,undefined);
  byText('Shuffle local').emit('click');assert.equal(byText('Shuffle local')['aria-pressed'],'false');
  assert(localCalls.some(c=>c[0]==='stop'&&c[1]===created[1].id));
  byText('Play here').emit('click');await flush();await flush();
  assert.equal(calls.filter(c=>c[0]==='play'||c[0]==='control').length,nativeBefore);
  capability=()=>Promise.reject(Object.assign(Error('offline'),{status:503}));
  ctx.refreshMusicVisibility('local');await flush();assert.equal(tab.hidden,false);
  assert(byText('Song'),'transient capability failure leaves the mounted view intact');
  nowToggle.emit('click');assert.equal(persistentHost.dataset.nowPlaying,'true');
  ctx.selectModule('overview');assert(shellSource.closed);assert.equal(persistentHost.dataset.nowPlaying,'false');assert.equal(host.children.length,0);await flush();
  assert.equal(persistentHost.hidden,false);assert.equal(persistentHost.dataset.musicExpanded,'false');
  assert.equal(persistentHost.find(e=>e.tagName==='audio'),audio);
  assert.equal(audio.src,'/audio/'+created[2].id);assert.equal(audio.paused,false);
  assert(!localCalls.some(c=>c[0]==='stop'&&c[1]===created[2].id),'navigation must not retire active local playback');
  byText('Open music').emit('click');await flush();assert.equal(ctx.selectedModule,'music');
  assert.equal(persistentHost.find(e=>e.tagName==='audio'),audio);assert.equal(created.length,3);
  assert.equal(persistentHost.dataset.musicExpanded,'true');
  assert.equal(queuePanel.hidden,false,'same open queue persists across module navigation');
  assert.equal(persistentHost.find(e=>e.className==='suite-music-queue-panel'),queuePanel);
  queueToggle.emit('click');assert.equal(queuePanel.hidden,true);
  assert.equal(audio.src,'/audio/'+created[2].id);
  // The actual owner registers the cancellation callback with the shared shell.
  // Claiming another playback must stop immediately, not just hide the UI.
  ctx.resetMusicVisibility();await flush();
  assert(localCalls.some(c=>c[0]==='stop'&&c[1]===created[2].id&&c[2]===true));
  assert(persistentHost.hidden);assert.equal(persistentHost.children.length,0);extraHost=null;
  // Late create after disposal must also be retired without starting audio.
  let localOwner;
  window.VdrSuitePlaybackShell={
    claimMusic(owner){localOwner=owner;},
    releaseMusic(owner){if(localOwner===owner)localOwner=null;}
  };
  let releaseCreate;delayedCreate=new Promise(resolve=>{releaseCreate=resolve;});
  const late=window.VdrSuiteMusic.mount(host,{api:shellApi,backendId:'local',locale:'en',providerFeatures:{catalog:true,independentAudio:true}});
  await flush();byText('Tracks').emit('click');await flush();byText('Play here').emit('click');await flush();
  assert.equal(typeof localOwner,'function');localOwner();
  assert.equal(localOwner,null);late.dispose();releaseCreate();await flush();await flush();
  delete window.VdrSuitePlaybackShell;
  assert(localCalls.some(c=>c[0]==='stop'&&c[1]===created[3].id&&c[2]===true));
  // A separate real mount with Web Audio verifies output gain, including
  // album fallback, missing peaks and independent native playback.
  const gainNodes=[];
  window.AudioContext=class {
    constructor(){this.state='running';this.destination={};}
    createGain(){const node={gain:{value:1},connect(){}};gainNodes.push(node);return node;}
    createMediaElementSource(element){assert.equal(element.tagName,'audio');return {connect(){}};}
    resume(){return Promise.resolve();}
    close(){this.state='closed';return Promise.resolve();}
  };
  delayedCreate=null;
  const gainApi={...shellApi,createMusicSession:async(o,id)=>({mediaSession:{
    id:'ms_'+'f'.repeat(32),trackId:id,replayGain:{trackGainMilliDb:-6000,trackPeakMillionths:750000,albumGainMilliDb:6000,albumPeakMillionths:2000000}
  }})};
  const gainMount=window.VdrSuiteMusic.mount(host,{api:gainApi,backendId:'local',locale:'en',providerFeatures:{catalog:true,independentAudio:true,replayGain:true}});
  await flush();byText('Tracks').emit('click');await flush();
  byText('ReplayGain track').emit('click');byText('Play here').emit('click');await flush();
  assert(Math.abs(gainNodes[0].gain.value-Math.pow(10,-0.3))<1e-8);
  byText('ReplayGain album').emit('click');assert.equal(gainNodes[0].gain.value,0.4995);
  byText('ReplayGain off').emit('click');assert.equal(gainNodes[0].gain.value,1);
  gainMount.dispose();delete window.AudioContext;

  // Real production mount, deterministic Web Audio clock and exact byte
  // responses. This verifies scheduled sample intervals, not a physical DAC.
  const tracks=[
    {trackId:'101',title:'First',artist:'A',album:'Release',durationMs:4000},
    {trackId:'102',title:'Second',artist:'A',album:'Release',durationMs:4000},
    {trackId:'103',title:'Third',artist:'A',album:'Release',durationMs:4000}
  ];
  const contexts=[],bufferCalls=[],bufferSessions=[],decoded=[];
  let encodedSize='4';
  window.AbortController=AbortController;
  window.AudioContext=class {
    constructor(){this.state='running';this.destination={};this.currentTime=10;this.sampleRate=48000;this.sources=[];this.gains=[];contexts.push(this);}
    createGain(){const node={gain:{value:1},connect(){},disconnect(){}};this.gains.push(node);return node;}
    createMediaElementSource(){return {connect(){}};}
    createBufferSource(){
      const node={onended:null,connect(gain){this.gainNode=gain;},disconnect(){this.disconnected=true;},
        start(when,offset){this.when=when;this.offset=offset;},stop(){this.stopped=true;}};
      this.sources.push(node);return node;
    }
    decodeAudioData(bytes){
      decoded.push(Array.from(new Uint8Array(bytes)));
      return Promise.resolve({duration:4,length:192000,numberOfChannels:2,sampleRate:48000});
    }
    resume(){this.state='running';return Promise.resolve();}
    suspend(){this.state='suspended';return Promise.resolve();}
    close(){this.state='closed';return Promise.resolve();}
  };
  window.fetch=async(url,init)=>{
    assert.equal(init.credentials,'same-origin');assert.equal(init.cache,'no-store');
    bufferCalls.push(['fetch',url]);
    let read=0;
    return {status:200,body:{getReader:()=>({
      read:async()=>read++?{done:true}:{done:false,value:new Uint8Array([1,2,3,4])},
      cancel:async()=>{},releaseLock(){}
    })}};
  };
  const bufferedApi={...api,
    getMusicCatalog:async(kind,o)=>kind==='tracks'?{items:tracks,more:false}:kind==='albums'?
      {items:[{title:'Release',albumId:'album',albumArtist:'A',trackCount:3}],more:false}:{items:[],more:false},
    createMusicSession:async(o,id)=>{
      const session={id:'ms_'+String(bufferSessions.length+1).padStart(32,'0'),trackId:id,byteLength:encodedSize,
        replayGain:{trackGainMilliDb:id==='101'?-6000:6000,trackPeakMillionths:2000000,
          albumGainMilliDb:null,albumPeakMillionths:null}};
      bufferSessions.push(session);bufferCalls.push(['create',id,session.id]);return {mediaSession:session};
    },
    stopMusicSession:async(o,id)=>bufferCalls.push(['stop',id]),
    markMusicHeard:async(o,id)=>bufferCalls.push(['heard',id]),
    musicAudioUrl:session=>'/audio/'+session.id
  };
  const bufferedMount=window.VdrSuiteMusic.mount(host,{api:bufferedApi,backendId:'local',locale:'en',
    providerFeatures:{catalog:true,albumIdentity:true,independentAudio:true,replayGain:true,artwork:true,recentlyListened:true}});
  await flush();
  byText('ReplayGain album').emit('click');byText('Gapless').emit('click');
  byText('Play here').emit('click');
  for(let i=0;i<8;i++)await flush();
  const context=contexts.at(-1),first=context.sources[0],second=context.sources[1];
  assert(first&&second,'both decoded tracks scheduled');
  assert.equal(bufferCalls.filter(c=>c[0]==='heard').length,0,'scheduled/prefetched is not heard');
  assert.equal(first.when,10.035);assert.equal(second.when,first.when+192000/48000);
  assert.equal(first.offset,0);assert.equal(second.offset,0);
  assert.equal(first.gainNode.gain.value,0.4995); // album tag absent; track peak clamp
  assert.equal(second.gainNode.gain.value,0.4995);
  assert.deepEqual(decoded.slice(0,2),[[1,2,3,4],[1,2,3,4]]);
  const bufferedAudio=host.find(e=>e.tagName==='audio');assert.equal(bufferedAudio.hidden,true);
  const localSeek=host.find(e=>e['aria-label']==='Local playback position');
  const localVolume=host.find(e=>e['aria-label']==='Local volume');
  assert.equal(localSeek.parentNode.className,'suite-music-controls suite-music-buffer-controls');
  assert.equal(localSeek.parentNode['aria-label'],'Local gapless playback');
  assert.equal(localSeek.parentNode.hidden,false);
  const bufferedPlay=localSeek.parentNode.children[0];
  bufferedPlay.emit('click');await flush();assert.equal(context.state,'suspended');
  context.currentTime=11;localSeek.value='2';localSeek.emit('change');
  assert(first.stopped&&second.stopped);
  const resumed=context.sources[2],scheduled=context.sources[3];
  assert.equal(resumed.offset,2);assert.equal(scheduled.when,resumed.when+2);
  assert.equal(context.state,'suspended');
  bufferedPlay.emit('click');await flush();assert.equal(context.state,'running');
  localVolume.value='0.25';localVolume.emit('input');
  assert(context.gains.some(g=>g.gain.value===0.25));
  context.currentTime=scheduled.when;resumed.onended();
  for(let i=0;i<6;i++)await flush();
  assert.equal(bufferedAudio.hidden,true);
  const playingCover=host.find(e=>e.className==='suite-music-cover suite-music-browser-cover');
  assert.equal(playingCover.src,'/art/102');
  assert(bufferCalls.some(c=>c[0]==='heard'&&c[1]===bufferSessions[0].id));
  assert(!bufferCalls.some(c=>c[0]==='heard'&&c[1]===bufferSessions[2].id),'prefetched successor is not heard');
  assert.equal(bufferCalls.filter(c=>c[0]==='create'&&c[1]==='102').length,1);
  assert(context.sources[4]&&context.sources[4].when===scheduled.when+4);
  // Shuffle toggles preserve the current track; turning it off restores
  // the upcoming original order. Stop cancels both scheduled sources.
  byText('Shuffle local').emit('click');byText('Shuffle local').emit('click');
  byText('Stop local').emit('click');for(let i=0;i<5;i++)await flush();
  assert(scheduled.stopped);assert.equal(bufferedAudio.hidden,false);assert.equal(playingCover.hidden,true);
  assert.equal(localSeek.parentNode.hidden,true);
  assert(bufferSessions.every(s=>bufferCalls.some(c=>c[0]==='stop'&&c[1]===s.id)));
  // A large source uses direct playback, without fetching/decoding it.
  encodedSize=String(49*1024*1024);
  const fetchBefore=bufferCalls.filter(c=>c[0]==='fetch').length;
  byText('Tracks').emit('click');await flush();byText('Play here').emit('click');
  for(let i=0;i<5;i++)await flush();
  assert.equal(bufferedAudio.hidden,false);assert.equal(bufferedAudio.paused,false);
  assert.equal(bufferCalls.filter(c=>c[0]==='fetch').length,fetchBefore);
  bufferedMount.dispose();await flush();assert.equal(context.state,'closed');
  delete window.AudioContext;delete window.AbortController;
  let resolveOld;
  capability=()=>new Promise(resolve=>{resolveOld=resolve;});
  ctx.refreshMusicVisibility('local');ctx.resetMusicVisibility();ctx.selectedBackendId='other';
  resolveOld({enabled:true,providerFeatures:{}});await flush();
  assert.equal(tab.hidden,true,'old backend response must not restore tab');
  // Production Home action: start on the same persistent owner without
  // mounting the full Music view. Hold an in-flight native Home read to
  // verify that a local playlist queue does not overlap it.
  ctx.selectedBackendId='local';ctx.selectedModule='overview';
  const directHome=doc.createElement('section');
  ctx.document.querySelector=s=>s.includes('data-home-zone')?directHome:s.includes('data-music-playback-host')?persistentHost:tab;
  capability=async()=>({enabled:true,providerFeatures:{catalog:true,independentAudio:true,recentlyListened:true}});
  let releaseCatalog,holdCatalog=false,activeReads=0,maxReads=0;
  const originalCatalog=shellApi.getMusicCatalog;
  shellApi.getMusicHistory=async()=>({playbackMode:'local',items:[{trackId:'42',title:'Previously heard'}]});
  shellApi.getMusicCatalog=async(kind,o)=>{
    ++activeReads;maxReads=Math.max(activeReads,maxReads);
    try{
      if(holdCatalog&&kind==='genres'){
        holdCatalog=false;await new Promise(resolve=>{releaseCatalog=resolve;});
      }
      return await originalCatalog(kind,o);
    }finally{--activeReads;}
  };
  ctx.refreshMusicVisibility('local');await flush();
  const homeCount=created.length;
  directHome.find(e=>e.tagName==='span'&&e.textContent==='Previously heard').parentNode.emit('click');
  await flush();assert.equal(ctx.selectedModule,'overview');assert.equal(host.children.length,0);
  assert.equal(created.length,homeCount+1);assert.equal(created.at(-1).trackId,'42');
  const homeAudio=persistentHost.find(e=>e.tagName==='audio');
  assert(homeAudio&&!homeAudio.paused);assert.equal(persistentHost.dataset.musicExpanded,'false');
  assert(localCalls.some(c=>c[0]==='heard'&&c[1]===created.at(-1).id));
  // Remount Home while music remains active, but hold a native read.
  ctx.clearMusicHome();holdCatalog=true;
  const previousPlayback=shellApi.getMusicPlayback;
  shellApi.getMusicPlayback=async(...args)=>{const data=await previousPlayback(...args);return {...data,playback:{...data.playback,libraryRevision:'changed-on-remount'}};};
  ctx.renderMusicHome();await flush();
  assert(releaseCatalog);ctx.ensureMusicBrowserOwner(ctx.musicViewOptions()).play('playlists',{playlistId:'opaque-list'},false);
  await flush();assert.equal(activeReads,1);assert.equal(maxReads,1);
  releaseCatalog();for(let i=0;i<5;i++)await flush();
  assert.equal(maxReads,1);assert.equal(ctx.selectedModule,'overview');
  assert.equal(persistentHost.find(e=>e.tagName==='audio'),homeAudio);
  const closingId=created.at(-1).id,nativeCommandsBeforeClose=calls.filter(c=>c[0]==='play'||c[0]==='control').length;
  const closeButton=persistentHost.find(e=>e['aria-label']==='Close player and stop playback');assert(closeButton);
  closeButton.emit('click');await flush();assert(persistentHost.hidden&&homeAudio.paused&&homeAudio.src===undefined);
  assert(localCalls.some(c=>c[0]==='stop'&&c[1]===closingId));assert.equal(calls.filter(c=>c[0]==='play'||c[0]==='control').length,nativeCommandsBeforeClose);
  ctx.resetMusicVisibility();await flush();assert(persistentHost.hidden&&directHome.hidden);
  shellApi.getMusicCatalog=originalCatalog;shellApi.getMusicPlayback=previousPlayback;
  console.log('test_music_mount passed');
}
run().catch(e=>{console.error(e);process.exitCode=1;});
