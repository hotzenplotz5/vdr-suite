(function(global){
  'use strict';
  // Same track/album semantics as native MP3. Never interpret missing tags
  // as zero dB; no boost without a trustworthy matching peak.
  function replayMultiplier(tags,mode){
    if(!tags||!['track','album'].includes(mode))return 1;
    const validGain=n=>Number.isInteger(n)&&n>=-60000&&n<=60000;
    const validPeak=n=>Number.isInteger(n)&&n>0&&n<=64000000;
    const album=mode==='album'&&validGain(tags.albumGainMilliDb);
    const gain=album?tags.albumGainMilliDb:tags.trackGainMilliDb;
    const peak=album?tags.albumPeakMillionths:tags.trackPeakMillionths;
    if(!validGain(gain))return 1;
    return Math.min(8,Math.pow(10,gain/20000),validPeak(peak)?999000/peak:1);
  }
  // Optional buffered transport for genuinely adjacent PCM intervals. The
  // same browser queue owns both direct and buffered playback. There is no
  // crossfade and no second native player. Keep only current and next.
  const BUFFER_MAX_ENCODED=48*1024*1024,BUFFER_MAX_PCM=96*1024*1024;
  async function decodeBounded(context,url,session,item,signal){
    const length=Number(session.byteLength),duration=Number(item.durationMs)/1000;
    if(typeof session.byteLength!=='string'||!/^[1-9][0-9]*$/.test(session.byteLength)||
       !Number.isSafeInteger(length)||length<=0||length>BUFFER_MAX_ENCODED||
       !Number.isFinite(duration)||duration<=0||duration*context.sampleRate*8>BUFFER_MAX_PCM||signal.aborted)
      throw Error('Track exceeds buffered playback budget');
    const response=await global.fetch(url,{credentials:'same-origin',cache:'no-store',signal});
    if(response.status!==200||!response.body||typeof response.body.getReader!=='function'||signal.aborted){
      if(response.body&&typeof response.body.cancel==='function')try{await response.body.cancel();}catch(_){}
      throw Error('Buffered audio response unavailable');
    }
    const reader=response.body.getReader(),encoded=new Uint8Array(length);
    let offset=0;
    try{
      for(;;){
        const {done,value}=await reader.read();
        if(done)break;
        if(!value||offset+value.byteLength>length)throw Error('Audio response length mismatch');
        encoded.set(value,offset);offset+=value.byteLength;
      }
      if(offset!==length||signal.aborted)throw Error('Audio response incomplete');
    }catch(error){try{await reader.cancel();}catch(_){}throw error;}
    finally{reader.releaseLock();}
    const buffer=await context.decodeAudioData(encoded.buffer);
    if(signal.aborted||!buffer||!Number.isFinite(buffer.duration)||buffer.duration<=0||
       !Number.isInteger(buffer.numberOfChannels)||buffer.numberOfChannels<1||buffer.numberOfChannels>2||
       !Number.isSafeInteger(buffer.length)||buffer.length<=0||buffer.sampleRate!==context.sampleRate||
       buffer.length*buffer.numberOfChannels*4>BUFFER_MAX_PCM)
      throw Error('Decoded audio exceeds buffered playback budget');
    return buffer;
  }
  function createGaplessTransport(context,onAdvance,onFinish,onPlayed){
    const master=context.createGain();master.connect(context.destination);
    let current=null,next=null,mode='off';
    function release(slot,stop){
      if(!slot)return;
      slot.source.onended=null;
      if(stop)try{slot.source.stop();}catch(_){}
      slot.source.disconnect();slot.gain.disconnect();
    }
    function schedule(data,when,offset=0){
      const source=context.createBufferSource(),gain=context.createGain();
      source.buffer=data.buffer;gain.gain.value=replayMultiplier(data.replayGain,mode);
      source.connect(gain);gain.connect(master);
      const slot={data,source,gain,when,offset,end:when+data.buffer.length/data.buffer.sampleRate-offset};
      source.onended=()=>{
        if(current!==slot)return;
        if(onPlayed)onPlayed(slot.data);
        release(slot,false);
        const successor=next;current=successor;next=null;
        if(successor)onAdvance(successor.data);
        else onFinish();
      };
      try{source.start(when,offset);}
      catch(error){release(slot,true);throw error;}
      return slot;
    }
    function clearNext(){
      // Once its clock interval starts, let the ended callback promote it.
      if(next&&next.when<=context.currentTime)return false;
      release(next,true);next=null;return true;
    }
    function stop(){release(next,true);release(current,true);current=next=null;}
    return {
      start(data){stop();current=schedule(data,context.currentTime+0.035);},
      stage(data){
        if(!current||!clearNext()||current.end<=context.currentTime+0.02)return false;
        // Exact endpoint of the decoded current buffer, not an ended-event
        // timestamp or HTMLMediaElement currentTime estimate.
        next=schedule(data,current.end);return true;
      },
      clearNext,stop,
      dispose(){stop();master.disconnect();},
      data(){return current&&current.data;},
      nextData(){return next&&next.data;},
      hasStarted(){return !!current&&context.state==='running'&&context.currentTime>current.when;},
      position(){return current?Math.max(0,Math.min(current.data.buffer.duration,current.offset+context.currentTime-current.when)):0;},
      seek(seconds){
        if(!current||!clearNextIfNotStarted())return false;
        const data=current.data,staged=next&&next.data;
        const offset=Math.max(0,Math.min(data.buffer.duration-0.001,seconds));
        stop();current=schedule(data,context.currentTime+0.035,offset);
        if(staged)next=schedule(staged,current.end);return true;
      },
      setVolume(value){master.gain.value=Math.max(0,Math.min(1,value));},
      setMode(value){
        mode=value;
        for(const slot of [current,next])if(slot)slot.gain.gain.value=replayMultiplier(slot.data.replayGain,mode);
      }
    };
    function clearNextIfNotStarted(){return !next||next.when>context.currentTime;}
  }
  // The native provider admits one catalog request at a time. Home, Music
  // views and the persistent browser queue share this client-side ordering;
  // no cache, polling or transport is created here. Obsolete queued reads
  // never reach the provider after a route change, logout or backend reset.
  const catalogReads=new Map();
  const artworkReads=new Map();
  function readCatalog(backendId,current,read,lane=catalogReads){
    const previous=lane.get(backendId)||Promise.resolve();
    const result=previous.then(()=>current()?read():null);
    const tail=result.then(()=>{},()=>{});
    lane.set(backendId,tail);
    void tail.then(()=>{if(lane.get(backendId)===tail)lane.delete(backendId);});
    return result;
  }
  function createBrowserOwner(host,options) {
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
    let disposed=false,expanded=false,hasTrack=false,queueOpen=false,optionsOpen=false,nowPlayingOpen=false;
    const opts=query=>({backendId,cache:'no-store',...(query?{query}:{})});
    const errorText=e=>String(e&&e.payload&&e.payload.error&&e.payload.error.code||e&&e.message||e);
    const clock=ms=>Number.isFinite(ms)&&ms>=0?Math.floor(ms/60000)+':'+String(Math.floor(ms/1000)%60).padStart(2,'0'):'—';
    const label=item=>[item.title,item.artist||item.albumArtist,item.trackCount===undefined?'':item.trackCount+' '+word('Titel','tracks')].filter(Boolean).join(' · ');
    const browserPanel=node('section',undefined,'suite-music-browser');
    browserPanel.setAttribute('aria-label',word('Musikplayer auf diesem Gerät','Music player on this device'));
    const browserEnabled=features.independentAudio===true&&typeof api.createMusicSession==='function'&&typeof api.stopMusicSession==='function'&&typeof api.musicAudioUrl==='function';
    const browserTitle=node('h3',word('Auf diesem Gerät','On this device'));
    const browserCover=node('img',undefined,'suite-music-cover suite-music-browser-cover');
    browserCover.alt=word('Cover der lokalen Wiedergabe','Local playback cover');browserCover.hidden=true;
    const browserInfo=node('p','');
    const nowPlayingLabel=node('p',word('Jetzt läuft · Auf diesem Gerät','Now playing · On this device'),'suite-music-now-playing-label');
    nowPlayingLabel.hidden=true;
    const nowPlayingPlaceholder=node('div','♫','suite-music-now-playing-placeholder');nowPlayingPlaceholder.hidden=true;nowPlayingPlaceholder.setAttribute('aria-hidden','true');
    const localLyricsNotice=node('p',word('Songtexte sind derzeit nur für den TV-Player verfügbar.','Lyrics are currently available only for the TV player.'),'suite-music-local-lyrics-notice');
    localLyricsNotice.hidden=true;
    let nowPlayingToggle=null,nowPlayingBack=null;
    function setNowPlaying(value){
      nowPlayingOpen=!!value&&hasTrack;
      syncVisibility();
      if(nowPlayingOpen&&nowPlayingBack)nowPlayingBack.focus();
      else if(nowPlayingToggle&&hasTrack)nowPlayingToggle.focus();
    }
    const browserStatus=node('p','','suite-music-status'),browserQueueStatus=node('p','');
    const browserQueueRows=node('div',undefined,'suite-music-browser-queue');
    const queuePanel=node('section',undefined,'suite-music-queue-panel'),queueHeader=node('div',undefined,'suite-music-queue-header');
    const queueTitle=node('h3',word('Lokale Warteschlange','Local queue'));
    queuePanel.setAttribute('aria-label',queueTitle.textContent);queuePanel.hidden=!!options.persistent;
    if(options.persistent)queuePanel.id='suite-music-local-queue';
    const queuePages=node('div',undefined,'suite-music-queue-pages');
    let queueStart=0,lastQueueIndex=-1,queueToggle=null;
    const queuePrevious=button(queuePages,word('Zurück','Previous'),()=>{queueStart=Math.max(0,queueStart-12);renderBrowserQueue(false);});
    const queueRange=node('span');queuePages.appendChild(queueRange);
    const queueNext=button(queuePages,word('Weiter','Next'),()=>{queueStart+=12;renderBrowserQueue(false);});
    queuePages.hidden=true;
    queueHeader.appendChild(queueTitle);
    queuePanel.append(queueHeader,browserQueueStatus,browserQueueRows,queuePages);
    function setQueueOpen(value){
      queueOpen=!!value;
      if(queueToggle)queueToggle.setAttribute('aria-expanded',String(queueOpen));
      syncVisibility();
    }
    const audio=browserEnabled?node('audio'):null;
    if(browserEnabled){
      audio.controls=true;audio.preload='metadata';audio.setAttribute('aria-label',word('Lokale Audiowiedergabe','Local audio playback'));
      browserStatus.setAttribute('role','status');
      browserPanel.append(browserTitle,browserInfo,browserCover,audio,browserStatus,queuePanel,nowPlayingLabel,nowPlayingPlaceholder,localLyricsNotice);
    }
    function syncVisibility(){
      if(!options.persistent)return;
      host.hidden=disposed||!browserEnabled||!hasTrack;
      host.dataset.musicExpanded=String(expanded);
      host.dataset.queueOpen=String(queueOpen);
      queuePanel.hidden=!queueOpen;
      host.dataset.optionsOpen=String(optionsOpen);
      if(!hasTrack||disposed)nowPlayingOpen=false;
      host.dataset.nowPlaying=String(nowPlayingOpen);
      nowPlayingLabel.hidden=!nowPlayingOpen;
      nowPlayingPlaceholder.hidden=!hasTrack||!browserCover.hidden;
      localLyricsNotice.hidden=!nowPlayingOpen||features.lyrics!==true;
      if(nowPlayingToggle)nowPlayingToggle.setAttribute('aria-expanded',String(nowPlayingOpen));
      if(nowPlayingBack)nowPlayingBack.hidden=!nowPlayingOpen;
    }
    function setExpanded(value){expanded=!!value;if(!expanded)nowPlayingOpen=false;syncVisibility();}
    // One browser-local element and queue. Native status/SSE never controls
    // this player. Serialize creates/stops, and retire late create responses.
    let browserEpoch=0,browserWork=Promise.resolve(),browserSession=null,directPlaybackEpoch=-1;
    let lastHeardSession='',historyWork=Promise.resolve();
    function markHeard(id){
      if(disposed||features.recentlyListened!==true||typeof api.markMusicHeard!=='function'||!id||id===lastHeardSession)return;
      lastHeardSession=id;
      historyWork=historyWork.catch(()=>{}).then(async()=>{
        if(disposed)return;
        await api.markMusicHeard(browserOpts(false),id);
        if(!disposed&&options.onHistoryChanged)options.onHistoryChanged();
      }).catch(()=>{}); // history failures must not stop audio or retry from the UI clock
    }
    const AudioContext=global.AudioContext||global.webkitAudioContext;
    let audioContext=null,directGain=null,replayMode='off';
    const gaplessCapable=!!(AudioContext&&AudioContext.prototype.decodeAudioData&&
      AudioContext.prototype.createBufferSource&&global.fetch&&global.AbortController);
    let gaplessRequested=false,bufferEngine=null,bufferLoadAbort=null,bufferPrefetchAbort=null;
    let bufferPrefetch=Promise.resolve(),bufferToken=0,bufferTarget=null,bufferTimer=null;
    let bufferControls=null,bufferPlay=null,bufferSeek=null,bufferVolume=null,bufferClock=null;
    const gaplessStatus=node('p','','suite-music-advanced');gaplessStatus.setAttribute('role','status');
    function refreshBufferedUi(){
      if(!bufferControls)return;
      const data=bufferEngine&&bufferEngine.data();
      bufferControls.hidden=!data;audio.hidden=!!data;
      if(data){
        const duration=data.buffer.duration,position=bufferEngine.position();
        if(bufferEngine.hasStarted())markHeard(data.sessionId);
        bufferSeek.max=String(duration);bufferSeek.value=String(position);
        bufferClock.textContent=clock(position*1000)+' / '+clock(duration*1000);
        bufferPlay.textContent=audioContext.state==='running'?'Pause':word('Wiedergabe','Play');
      }
    }
    function cancelPrefetch(){
      ++bufferToken;
      if(bufferPrefetchAbort)bufferPrefetchAbort.abort();
      bufferPrefetchAbort=null;bufferTarget=null;
    }
    function stopBuffered(){
      cancelPrefetch();
      if(bufferLoadAbort)bufferLoadAbort.abort();
      bufferLoadAbort=null;
      if(bufferEngine){bufferEngine.dispose();bufferEngine=null;}
      if(bufferTimer!==null){global.clearInterval(bufferTimer);bufferTimer=null;}
      refreshBufferedUi();
    }
    function nextBufferedItem(){
      if(browserIndex+1<browserQueue.length)return browserQueue[browserIndex+1];
      // A shuffled repeat cycle is re-permuted at the actual boundary.
      // Do not schedule an old first item in anticipation of that change.
      if(browserRepeat&&(!browserShuffle||browserQueue.length===1))return browserQueue[0];
      return null;
    }
    function prepareBufferedNext(){
      if(!bufferEngine||!bufferEngine.data())return;
      const item=gaplessRequested?nextBufferedItem():null;
      if(item&&bufferTarget===item)return;
      if(!bufferEngine.clearNext())return;
      cancelPrefetch();
      if(!item){gaplessStatus.textContent=word('Pufferwiedergabe','Buffered playback');return;}
      bufferTarget=item;
      const token=bufferToken,epoch=browserEpoch,engine=bufferEngine;
      const controller=new global.AbortController();bufferPrefetchAbort=controller;
      const valid=()=>!disposed&&epoch===browserEpoch&&token===bufferToken&&bufferEngine===engine&&!controller.signal.aborted;
      const previous=bufferPrefetch;
      gaplessStatus.textContent=word('Nächster Titel wird vorbereitet …','Preparing next track …');
      bufferPrefetch=previous.catch(()=>{}).then(async()=>{
        if(!valid())return;
        let session=null;
        try{
          const result=await api.createMusicSession(browserOpts(false),item.trackId);
          session=result&&result.mediaSession;
          if(!valid())return;
          if(!session||session.trackId!==item.trackId)throw Error('Unexpected music session');
          const buffer=await decodeBounded(audioContext,api.musicAudioUrl(session),session,item,controller.signal);
          if(!valid())return;
          const ready=engine.stage({item,buffer,replayGain:session.replayGain,sessionId:session.id});
          gaplessStatus.textContent=ready?word('Gapless: nächster Titel bereit','Gapless: next track ready'):
            word('Nächster Titel nicht rechtzeitig bereit','Next track not ready in time');
        }catch(error){
          if(valid())gaplessStatus.textContent=word('Kein nahtloser Übergang für diesen Titel','Gapless unavailable for this track');
        }finally{
          if(session)await retireBrowser(session,epoch,disposed||epoch!==browserEpoch);
          if(token===bufferToken)bufferPrefetchAbort=null;
        }
      });
    }
    async function startBuffered(item,session,epoch){
      if(!gaplessRequested||!gaplessCapable||!audioContext)return false;
      const controller=new global.AbortController();bufferLoadAbort=controller;
      try{
        const buffer=await decodeBounded(audioContext,api.musicAudioUrl(session),session,item,controller.signal);
        if(disposed||epoch!==browserEpoch||controller.signal.aborted)return false;
        const engine=createGaplessTransport(audioContext,data=>{
          if(disposed||bufferEngine!==engine||epoch!==browserEpoch)return;
          browserIndex=browserQueue.indexOf(data.item);paintBrowserTrack(data.item);
          bufferTarget=null;renderBrowserQueue();applyReplayGain();refreshBufferedUi();
          gaplessStatus.textContent=word('Nahtloser Übergang geplant und ausgeführt','Gapless transition scheduled and executed');
          prepareBufferedNext();
        },()=>{
          if(disposed||bufferEngine!==engine||epoch!==browserEpoch)return;
          // No scheduled successor: start the next title directly instead of
          // making a late decode extend the already broken transition.
          browserStep(1,true);
        },data=>markHeard(data.sessionId));
        bufferEngine=engine;
        engine.setMode(replayMode);engine.setVolume(audio.muted?0:Number.isFinite(audio.volume)?audio.volume:1);
        engine.start({item,buffer,replayGain:session.replayGain,sessionId:session.id});
        if(bufferVolume)bufferVolume.value=String(audio.muted?0:Number.isFinite(audio.volume)?audio.volume:1);
        browserSession=null;applyReplayGain();refreshBufferedUi();
        browserStatus.textContent='';
        gaplessStatus.textContent=word('Pufferwiedergabe','Buffered playback');
        if(typeof global.setInterval==='function')bufferTimer=global.setInterval(refreshBufferedUi,250);
        await retireBrowser(session,epoch,disposed||epoch!==browserEpoch);
        if(!disposed&&epoch===browserEpoch&&bufferEngine===engine)prepareBufferedNext();
        return true;
      }catch(error){
        if(!disposed&&epoch===browserEpoch){
          stopBuffered();gaplessStatus.textContent=word('Gapless nicht verfügbar – Direktwiedergabe','Gapless unavailable – direct playback');
        }
        return false;
      }finally{if(bufferLoadAbort===controller)bufferLoadAbort=null;}
    }
    const replayStatus=node('p','','suite-music-advanced');
    function ensureAudioContext(){
      if(!AudioContext)return null;
      if(!audioContext)audioContext=new AudioContext();
      if(audioContext.state!=='running')
        Promise.resolve(audioContext.resume()).catch(()=>{});
      return audioContext;
    }
    function ensureDirectGain(){
      if(directGain)return directGain;
      const context=ensureAudioContext();
      if(!context)return null;
      const gain=context.createGain();
      const input=context.createMediaElementSource(audio);
      input.connect(gain);gain.connect(context.destination);
      directGain=gain;return gain;
    }
    function applyReplayGain(){
      const buffered=bufferEngine&&bufferEngine.data();
      const tags=buffered?buffered.replayGain:browserSession&&browserSession.replayGain;
      const multiplier=replayMultiplier(tags,replayMode);
      if(directGain)directGain.gain.value=multiplier;
      if(bufferEngine)bufferEngine.setMode(replayMode);
      replayStatus.textContent=replayMode==='off'?'':!directGain&&!buffered
        ?word('ReplayGain nicht verfügbar','ReplayGain unavailable')
        :!tags||!(Number.isInteger(tags.trackGainMilliDb)||replayMode==='album'&&Number.isInteger(tags.albumGainMilliDb))
          ?word('Keine passenden ReplayGain-Tags','No matching ReplayGain tags')
          :word('ReplayGain angewendet: ','ReplayGain applied: ')+(20*Math.log10(multiplier)).toFixed(1)+' dB';
    }
    let browserQueue=[],browserIndex=-1,browserRepeat=false,browserShuffle=false,browserSequence=0;
    function appendBrowserItems(items){
      browserQueue.push(...items.map(item=>({...item,localOrder:++browserSequence})));
      reorderUpcoming();
    }
    function reorderUpcoming(){
      const start=Math.max(0,browserIndex+1);
      const upcoming=browserQueue.slice(start);
      if(browserShuffle){
        // Fisher-Yates only for unplayed entries; preserve current and history.
        for(let i=upcoming.length-1;i>0;--i){
          const j=Math.floor(Math.random()*(i+1));
          [upcoming[i],upcoming[j]]=[upcoming[j],upcoming[i]];
        }
      }else upcoming.sort((a,b)=>a.localOrder-b.localOrder);
      browserQueue.splice(start,upcoming.length,...upcoming);
    }
    function paintBrowserTrack(item){
      hasTrack=!!item;
      browserTitle.textContent=item?item.title:word('Auf diesem Gerät','On this device');
      browserInfo.textContent=item?[item.artist,item.album].filter(Boolean).join(' · '):'';
      browserTitle.title=browserTitle.textContent;browserInfo.title=browserInfo.textContent;
      browserCover.hidden=true;browserCover.removeAttribute('src');
      if(item&&features.artwork===true&&item.trackId){
        browserCover.src=api.musicArtworkUrl(opts({trackId:item.trackId}));browserCover.hidden=false;
      }
      syncVisibility();
    }
    browserCover.addEventListener('error',()=>{browserCover.hidden=true;syncVisibility();});
    const browserOpts=keepalive=>({...opts(),keepalive,headers:options.mutationHeaders?options.mutationHeaders():{}});
    function detachAudio(){
      if(!audio)return;
      directPlaybackEpoch=-1;audio.pause();audio.removeAttribute('src');audio.load();
    }
    function renderBrowserQueue(follow=true){
      if(!browserEnabled)return;
      if(follow&&lastQueueIndex!==browserIndex){queueStart=Math.floor(Math.max(0,browserIndex)/12)*12;lastQueueIndex=browserIndex;}
      queueStart=Math.max(0,Math.min(queueStart,Math.floor(Math.max(0,browserQueue.length-1)/12)*12));
      const end=Math.min(browserQueue.length,queueStart+12);
      browserQueueStatus.className='suite-music-browser-queue-status';
      browserQueueStatus.textContent=browserQueue.length
        ?word('Titel','Tracks')+': '+(browserIndex+1)+' / '+browserQueue.length
        :word('Keine Titel in der Warteschlange','Queue is empty');
      const children=[],active=doc.activeElement,activeIndex=active&&browserQueueRows.contains(active)?active.dataset.queueIndex:null;
      for(let index=queueStart;index<end;++index){
        const item=browserQueue[index],entry=node('button',undefined,'suite-music-queue-entry');entry.type='button';
        entry.dataset.queueIndex=String(index);entry.setAttribute('aria-label',label(item));entry.title=label(item);
        entry.setAttribute('aria-current',String(index===browserIndex));
        const position=node('span',index===browserIndex?'▶':String(index+1),'suite-music-queue-position');
        position.setAttribute('aria-hidden','true');
        const info=node('span',undefined,'suite-music-queue-info');
        info.appendChild(node('span',item.title,'suite-music-queue-title'));
        if(item.artist||item.albumArtist)info.appendChild(node('small',item.artist||item.albumArtist,'suite-music-queue-artist'));
        entry.append(position,info,node('span',clock(item.durationMs),'suite-music-queue-duration'));
        entry.addEventListener('click',()=>browserPlayIndex(index));children.push(entry);
      }
      browserQueueRows.replaceChildren(...children);
      if(activeIndex!==null)for(const entry of children)if(entry.dataset.queueIndex===activeIndex)entry.focus();
      queuePages.hidden=browserQueue.length<=12;
      queueRange.textContent=browserQueue.length?(queueStart+1)+'–'+end+' / '+browserQueue.length:'';
      queuePrevious.disabled=queueStart===0;queueNext.disabled=end===browserQueue.length;
    }
    async function retireBrowser(session,epoch,keepalive=false){
      if(!session)return;
      try{await api.stopMusicSession(browserOpts(keepalive),session.id);}
      catch(error){if(!disposed&&epoch===browserEpoch)
        browserStatus.textContent=word('Alte Sitzung konnte nicht bestätigt beendet werden: ','Old session stop was not confirmed: ')+errorText(error);}
    }
    function browserAction(action){
      if(!browserEnabled||disposed)return;
      const epoch=++browserEpoch;
      const pendingBuffer=bufferPrefetch;stopBuffered();detachAudio();
      if(audioContext)ensureAudioContext();
      browserWork=browserWork.catch(()=>{}).then(async()=>{
        const old=browserSession;browserSession=null;applyReplayGain();
        await retireBrowser(old,epoch);
        await pendingBuffer.catch(()=>{});
        if(disposed||epoch!==browserEpoch)return;
        await action(epoch);
      }).catch(error=>{
        if(!disposed&&epoch===browserEpoch){
          const code=error&&error.payload&&error.payload.error&&error.payload.error.code;
          if(options.onRevoked&&([401,403].includes(error&&error.status)||error&&error.status===404&&code==='music_disabled')){
            options.onRevoked();return;
          }
          browserStatus.textContent=word('Lokale Wiedergabe fehlgeschlagen: ','Local playback failed: ')+errorText(error);
        }
      });
    }
    async function loadBrowserTrack(item,epoch,forceDirect=false){
      paintBrowserTrack(item);
      browserStatus.textContent=word('Wird geöffnet …','Opening …');
      const result=await api.createMusicSession(browserOpts(false),item.trackId);
      const session=result&&result.mediaSession;
      if(disposed||epoch!==browserEpoch){await retireBrowser(session,epoch,true);return;}
      if(!session)throw Error('Missing media session');
      browserSession=session;applyReplayGain();
      if(!forceDirect&&await startBuffered(item,session,epoch))return;
      if(disposed||epoch!==browserEpoch)return;
      try{
        if(replayMode!=='off'&&!directGain){
          try{ensureDirectGain();applyReplayGain();}catch(_){applyReplayGain();}
        }
        if(forceDirect&&gaplessRequested)gaplessStatus.textContent=word('Direktwiedergabe – Übergang nicht nahtlos','Direct playback – transition not gapless');
        directPlaybackEpoch=epoch;audio.src=api.musicAudioUrl(session);
        // Do not block subsequent owner commands on an unresolved play()
        // promise (for example browser autoplay policy or slow buffering).
        Promise.resolve(audio.play()).then(()=>{
          if(!disposed&&epoch===browserEpoch){browserStatus.textContent='';if(!audio.paused)markHeard(session.id);}
        }).catch(error=>{
          if(!disposed&&epoch===browserEpoch)
            browserStatus.textContent=error&&error.name==='NotAllowedError'
              ?word('Zum Starten Play drücken.','Press Play to start.')
              :word('Audio kann nicht wiedergegeben werden: ','Audio cannot be played: ')+errorText(error);
        });
      }catch(error){
        browserSession=null;await retireBrowser(session,epoch);
        throw error;
      }
    }
    function claimLocalPlayback(){
      const shell=global.VdrSuitePlaybackShell;
      if(shell&&typeof shell.claimMusic==='function')shell.claimMusic(abandonBrowser);
    }
    function releaseLocalPlayback(){
      const shell=global.VdrSuitePlaybackShell;
      if(shell&&typeof shell.releaseMusic==='function')shell.releaseMusic(abandonBrowser);
    }
    function browserPlayIndex(index,forceDirect=false){
      const item=browserQueue[index];if(!item||disposed)return;
      claimLocalPlayback();
      browserIndex=index;renderBrowserQueue();
      browserAction(epoch=>loadBrowserTrack(item,epoch,forceDirect));
    }
    function browserStep(delta,forceDirect=false){
      let next=browserIndex+delta;
      if(browserRepeat&&browserQueue.length){
        if(delta>0&&next===browserQueue.length&&browserShuffle&&browserQueue.length>1){
          const last=browserQueue[browserIndex];
          browserIndex=-1;reorderUpcoming();
          if(browserQueue[0]===last)browserQueue.push(browserQueue.shift());
          next=0;
        }else next=(next+browserQueue.length)%browserQueue.length;
      }
      if(next<0||next>=browserQueue.length){
        if(delta>0)stopBrowser();
        return;
      }
      browserPlayIndex(next,forceDirect);
    }
    function stopBrowser(){
      releaseLocalPlayback();
      browserAction(async()=>{
        browserIndex=-1;paintBrowserTrack(null);reorderUpcoming();
        browserStatus.textContent='';gaplessStatus.textContent=gaplessRequested?word('Gapless ab dem nächsten Titel','Gapless from next track'):'';renderBrowserQueue();
      });
    }
    async function browserItems(kind,item,epoch){
      if(kind==='tracks')return [item];
      const query=kind==='albums'?{albumId:item.albumId}:{playlistId:item.playlistId};
      const items=[];
      for(let offset=0;;offset+=12){
        if(disposed||epoch!==browserEpoch)return null;
        const data=await readCatalog(backendId,()=>!disposed&&epoch===browserEpoch,
          ()=>api.getMusicCatalog('tracks',opts({...query,offset,limit:12})));
        if(!data||disposed||epoch!==browserEpoch)return null;
        const page=Array.isArray(data.items)?data.items:[];
        items.push(...page.filter(track=>typeof track.trackId==='string'));
        if(!data.more)return items;
        if(!page.length)throw Error('Incomplete music page');
      }
    }
    function playBrowser(kind,item,enqueue){
      if(!browserEnabled||disposed)return;
      if(enqueue){
        const epoch=browserEpoch;
        browserWork=browserWork.catch(()=>{}).then(async()=>{
          const items=await browserItems(kind,item,epoch);
          if(items&&!disposed&&epoch===browserEpoch){appendBrowserItems(items);renderBrowserQueue();prepareBufferedNext();}
        }).catch(error=>{if(!disposed&&epoch===browserEpoch)browserStatus.textContent=errorText(error);});
        return;
      }
      claimLocalPlayback();
      browserAction(async epoch=>{
        const items=await browserItems(kind,item,epoch);
        if(!items||disposed||epoch!==browserEpoch)return;
        browserQueue=[];browserIndex=-1;browserSequence=0;queueStart=0;lastQueueIndex=-1;appendBrowserItems(items);
        browserIndex=browserQueue.length?0:-1;renderBrowserQueue();
        if(browserQueue.length)await loadBrowserTrack(browserQueue[0],epoch);
        else {releaseLocalPlayback();browserStatus.textContent=word('Keine Titel','No tracks');}
      });
    }
    function abandonBrowser(){
      releaseLocalPlayback();
      ++browserEpoch;stopBuffered();detachAudio();
      const session=browserSession;browserSession=null;applyReplayGain();
      void retireBrowser(session,browserEpoch,true);
      browserIndex=-1;paintBrowserTrack(null);renderBrowserQueue();
    }
    if(browserEnabled){
      const transport=node('div',undefined,'suite-music-controls suite-music-browser-transport');
      transport.setAttribute('role','group');transport.setAttribute('aria-label',word('Lokale Wiedergabesteuerung','Local playback controls'));
      function iconControl(parent,icon,label,action){const b=button(parent,icon,action);b.setAttribute('aria-label',label);b.title=label;return b;}
      iconControl(transport,'⏮',word('Lokal vorheriger Titel','Local previous'),()=>browserStep(-1));
      iconControl(transport,'■',word('Lokal stoppen','Stop local'),stopBrowser);
      iconControl(transport,'⏭',word('Lokal nächster Titel','Local next'),()=>browserStep(1));
      const repeatLocal=button(transport,word('Lokal wiederholen','Repeat local'),()=>{
        browserRepeat=!browserRepeat;repeatLocal.setAttribute('aria-pressed',String(browserRepeat));prepareBufferedNext();
      });
      repeatLocal.className='suite-music-advanced';repeatLocal.setAttribute('aria-pressed','false');
      const shuffleLocal=button(transport,word('Lokal Zufall','Shuffle local'),()=>{
        browserShuffle=!browserShuffle;shuffleLocal.setAttribute('aria-pressed',String(browserShuffle));
        reorderUpcoming();renderBrowserQueue();prepareBufferedNext();
      });
      shuffleLocal.className='suite-music-advanced';shuffleLocal.setAttribute('aria-pressed','false');
      if(options.persistent){
        nowPlayingToggle=iconControl(transport,'⤢',word('Jetzt läuft öffnen','Open now playing'),()=>setNowPlaying(!nowPlayingOpen));
        nowPlayingToggle.className='suite-music-now-playing-toggle';nowPlayingToggle.setAttribute('aria-expanded','false');
        browserCover.addEventListener('click',()=>setNowPlaying(!nowPlayingOpen));
        nowPlayingPlaceholder.addEventListener('click',()=>setNowPlaying(!nowPlayingOpen));
        nowPlayingBack=button(browserPanel,word('‹ Zum Miniplayer','‹ Miniplayer'),()=>setNowPlaying(false));
        nowPlayingBack.className='suite-music-now-playing-back';nowPlayingBack.hidden=true;
        browserPanel.addEventListener('keydown',event=>{if(nowPlayingOpen&&event.key==='Escape'){event.preventDefault();setNowPlaying(false);}});
        queueToggle=iconControl(transport,'☰',word('Warteschlange','Local queue'),()=>setQueueOpen(!queueOpen));
        queueToggle.setAttribute('aria-expanded','false');queueToggle.setAttribute('aria-controls',queuePanel.id);
        const queueClose=iconControl(queueHeader,'×',word('Warteschlange schließen','Close queue'),()=>{
          setQueueOpen(false);queueToggle.focus();
        });
        queueClose.className='suite-music-queue-close';
        const settingsToggle=iconControl(transport,'⋯',word('Wiedergabeoptionen','Playback options'),()=>{optionsOpen=!optionsOpen;settingsToggle.setAttribute('aria-expanded',String(optionsOpen));syncVisibility();});
        settingsToggle.setAttribute('aria-expanded','false');
        const close=iconControl(browserPanel,'×',word('Player schließen und Wiedergabe beenden','Close player and stop playback'),()=>{
          expanded=false;optionsOpen=false;queueOpen=false;abandonBrowser();browserStatus.textContent='';
          queueToggle.setAttribute('aria-expanded','false');settingsToggle.setAttribute('aria-expanded','false');syncVisibility();
        });
        close.className='suite-music-close';
        if(typeof options.openMusic==='function'){
          const open=button(transport,word('Musik öffnen','Open music'),options.openMusic);
          open.className='suite-music-open-full';
        }
      }
      browserPanel.appendChild(transport);
      if(gaplessCapable){
        const gapless=button(transport,'Gapless',()=>{
          gaplessRequested=!gaplessRequested;
          if(gaplessRequested){
            try{if(!ensureAudioContext())throw Error('Web Audio unavailable');}
            catch(error){gaplessRequested=false;gaplessStatus.textContent=word('Gapless nicht verfügbar','Gapless unavailable');return;}
          }
          gapless.setAttribute('aria-pressed',String(gaplessRequested));
          gaplessStatus.textContent=gaplessRequested?word('Gapless ab dem nächsten Titel','Gapless from next track'):
            word('Direktwiedergabe ab dem nächsten Titel','Direct playback from next track');
          prepareBufferedNext();
        });
        gapless.className='suite-music-advanced';gapless.setAttribute('aria-pressed','false');
        bufferControls=node('div',undefined,'suite-music-controls suite-music-buffer-controls');bufferControls.hidden=true;
        bufferControls.setAttribute('role','group');bufferControls.setAttribute('aria-label',word('Lokale Gapless-Wiedergabe','Local gapless playback'));
        bufferPlay=button(bufferControls,'Pause',()=>{
          if(!bufferEngine)return;
          const action=audioContext.state==='running'?audioContext.suspend():audioContext.resume();
          Promise.resolve(action).then(refreshBufferedUi).catch(()=>{});
        });
        bufferSeek=node('input');bufferSeek.type='range';bufferSeek.min='0';bufferSeek.step='0.1';
        bufferSeek.setAttribute('aria-label',word('Lokale Wiedergabeposition','Local playback position'));
        bufferSeek.addEventListener('change',()=>{if(bufferEngine){bufferEngine.seek(Number(bufferSeek.value));refreshBufferedUi();}});
        bufferVolume=node('input');bufferVolume.type='range';bufferVolume.min='0';bufferVolume.max='1';bufferVolume.step='0.01';bufferVolume.value='1';
        bufferVolume.setAttribute('aria-label',word('Lokale Lautstärke','Local volume'));
        bufferVolume.addEventListener('input',()=>{
          const value=Number(bufferVolume.value);audio.volume=value;audio.muted=false;if(bufferEngine)bufferEngine.setVolume(value);
        });
        bufferClock=node('span','');bufferControls.append(bufferSeek,bufferClock,bufferVolume);
        browserPanel.append(bufferControls,gaplessStatus);
      }
      if(features.replayGain===true&&AudioContext){
        const gainControls=node('div',undefined,'suite-music-controls suite-music-advanced');
        const choices=[];
        for(const [mode,de,enLabel] of [['off','ReplayGain aus','ReplayGain off'],['track','ReplayGain Titel','ReplayGain track'],['album','ReplayGain Album','ReplayGain album']]){
          const choice=button(gainControls,word(de,enLabel),()=>{
            if(mode!=='off'){
              try{if(!bufferEngine&&!ensureDirectGain())throw Error('Web Audio unavailable');}
              catch(error){replayStatus.textContent=word('ReplayGain nicht verfügbar','ReplayGain unavailable');return;}
            }
            replayMode=mode;
            for(const [value,element] of choices)element.setAttribute('aria-pressed',String(value===mode));
            applyReplayGain();
          });
          choice.setAttribute('aria-pressed',String(mode===replayMode));choices.push([mode,choice]);
        }
        browserPanel.append(gainControls,replayStatus);
      }
      audio.addEventListener('playing',()=>{if(browserSession&&directPlaybackEpoch===browserEpoch&&!audio.paused)markHeard(browserSession.id);});
      audio.addEventListener('ended',()=>{if(browserSession&&audio.ended)browserStep(1);});
      audio.addEventListener('error',()=>{if(browserSession&&audio.error)
        browserStatus.textContent=word('Datei oder Audioformat nicht verfügbar.','File or audio format unavailable.');});
      if(typeof global.addEventListener==='function')global.addEventListener('pagehide',abandonBrowser);
    }
    if(options.persistent&&browserEnabled){host.replaceChildren(browserPanel);syncVisibility();}
    return {enabled:browserEnabled,panel:browserPanel,play:playBrowser,setExpanded,
      dispose(){
        if(disposed)return;disposed=true;
        if(browserEnabled){
          abandonBrowser();
          if(audioContext)Promise.resolve(audioContext.close()).catch(()=>{});
          if(typeof global.removeEventListener==='function')global.removeEventListener('pagehide',abandonBrowser);
        }
        browserPanel.remove();syncVisibility();
      }};
  }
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
        '.suite-music-player{position:relative;padding-right:2.5rem;display:grid;grid-template-columns:minmax(0,1fr) minmax(140px,300px);gap:1rem;align-items:start}'+
        '.suite-music-cover{width:100%;aspect-ratio:1;object-fit:contain;background:#15191f;border-radius:14px}'+
        '.suite-music h2{font-size:clamp(1.6rem,3vw,2.4rem);margin:.2rem 0 1rem}.suite-music h3{margin:.5rem 0;font-size:1.25rem}'+
        '.suite-music nav{gap:.4rem}.suite-music nav button[aria-current=page]{background:#244759;border-color:#69d5df;color:#f1fbff}'+
        '.suite-music-search{display:flex;gap:.5rem;max-width:36rem;margin:1rem 0}.suite-music-search input{flex:1;min-width:0;font:inherit;color:inherit;background:var(--surface,#182333);border:1px solid #48505c;border-radius:10px;padding:.7rem 1rem}'+
        '.suite-music-album-header{display:grid;grid-template-columns:clamp(100px,17vw,190px) minmax(0,1fr);gap:1.25rem;align-items:center;margin:1rem 0 1.5rem;padding:1rem;border:1px solid #48505c66;border-radius:16px;background:linear-gradient(125deg,#526a7c29,transparent)}'+
        '.suite-music-album-header .suite-music-cover{display:block;width:100%;margin:0}.suite-music-album-header h3{font-size:clamp(1.35rem,3vw,2rem);overflow-wrap:anywhere}.suite-music-album-header p{margin:.4rem 0;color:inherit;opacity:.8}'+
        '.suite-music-album-header .suite-music-item-actions{justify-content:flex-start;flex-wrap:wrap}'+
        '.suite-music-rows[data-layout=albums]{grid-template-columns:repeat(auto-fill,minmax(min(100%,165px),1fr));gap:1rem;align-items:start}'+
        '.suite-music-artist-header{display:grid;grid-template-columns:clamp(72px,12vw,132px) minmax(0,1fr);align-items:center;gap:1.2rem;padding:1rem;margin:1rem 0;border:1px solid #899bb429;border-radius:16px;background:linear-gradient(125deg,#526a7c29,transparent)}'+
        '.suite-music-artist-header h3{font-size:clamp(1.4rem,3vw,2.4rem);overflow-wrap:anywhere;margin:.3rem 0}.suite-music-artist-header p{margin:.25rem 0;opacity:.8}.suite-music-artist-header .suite-music-artist-type{font-size:.8rem;text-transform:uppercase;letter-spacing:.08em}'+
        '.suite-music-artist-avatar{display:grid;place-items:center;aspect-ratio:1;border-radius:50%;background:#29394a;color:#dce8f4;font-size:clamp(1.2rem,4vw,2.4rem);font-weight:600;flex:none}'+
        '.suite-music-rows[data-layout=artists]{grid-template-columns:repeat(auto-fill,minmax(min(100%,240px),1fr));gap:.65rem}.suite-music-artist-card{min-width:0}.suite-music .suite-music-artist-card>button{width:100%;display:grid;grid-template-columns:3rem minmax(0,1fr);gap:.8rem;align-items:center;text-align:left;border:1px solid #899bb429;background:#899bb40c;border-radius:12px;padding:.65rem}.suite-music-artist-card .suite-music-artist-avatar{font-size:1.05rem}.suite-music-artist-card .suite-music-item-subtitle{margin-top:.2rem}'+
        '@media(max-width:600px){.suite-music-artist-header{gap:.7rem;padding:.65rem}.suite-music-rows[data-layout=artists]{grid-template-columns:1fr}}'+
        '.suite-music-album-card{display:flex;flex-direction:column;min-width:0;gap:.45rem;padding:.65rem;background:#899bb414;border:1px solid #899bb429;border-radius:14px}'+
        '.suite-music .suite-music-album-card>button:first-child{display:flex;flex-direction:column;align-items:stretch;width:100%;min-width:0;padding:0;border:0;border-radius:9px;text-align:left;background:transparent;gap:.35rem}'+
        '.suite-music-art-frame{position:relative;display:grid;place-items:center;overflow:hidden;aspect-ratio:1;border-radius:9px;background:linear-gradient(145deg,#33465d,#202a3b);color:#e0eaf8}'+
        '.suite-music-art-frame .suite-music-cover{width:100%;height:100%;object-fit:contain;border-radius:0}.suite-music-art-placeholder{font-size:clamp(2rem,4vw,3rem);opacity:.7}'+
        '.suite-music-item-title{display:block;font-weight:650;overflow:hidden;text-overflow:ellipsis;white-space:nowrap;max-width:100%}.suite-music-item-subtitle{display:block;font-size:.82rem;opacity:.8;overflow:hidden;text-overflow:ellipsis;white-space:nowrap;max-width:100%}'+
        '.suite-music-item-actions{display:flex;gap:.35rem;align-items:center;min-width:0;flex-wrap:wrap}.suite-music .suite-music-item-actions button{border-radius:8px;padding:.42rem .65rem;font-size:.85rem}.suite-music .suite-music-play-here{background:#215362;border-color:#4699a8;color:#f5fcff}'+
        '.suite-music-album-card .suite-music-item-actions{justify-content:space-between}.suite-music-album-card .suite-music-item-actions button{flex:1}'+
        '.suite-music-row[data-layout=track]>button:first-child{display:flex;flex-direction:column;gap:.18rem;background:transparent;border-color:transparent;padding:.65rem;text-align:left}'+
        '.suite-music-row[data-layout=track]{border:1px solid #899bb429;border-radius:10px;padding:.25rem .4rem;background:#899bb40c}'+
        '.suite-music-rows[data-layout=album-tracks]{gap:0;border-top:1px solid #899bb429}'+
        '.suite-music-row[data-album-track=true]{border:0;border-bottom:1px solid #899bb429;border-radius:0;background:transparent;padding:.35rem .25rem;gap:.45rem}.suite-music .suite-music-row[data-album-track=true]>button:first-child{display:grid;grid-template-columns:2rem minmax(0,1fr) 3.25rem;align-items:center;gap:.6rem;min-width:0;padding:.6rem .25rem;border-radius:8px}.suite-music .suite-music-row[data-album-track=true]>button:first-child:hover{background:#899bb414}'+
        '.suite-music-track-position,.suite-music-track-duration{font-variant-numeric:tabular-nums;opacity:.72;font-size:.85rem;text-align:right}.suite-music-track-position{text-align:center}.suite-music-track-main{min-width:0;display:block}.suite-music-album-track-heading{margin:1rem 0 .45rem}'+
        '@media(max-width:600px){.suite-music .suite-music-row[data-album-track=true]>button:first-child{grid-template-columns:1.55rem minmax(0,1fr) 2.75rem;gap:.35rem;flex-basis:100%}.suite-music-row[data-album-track=true]>.suite-music-item-actions{margin-left:1.8rem}}'+
        '.suite-music-playlist-editor{margin:.75rem 0;padding:1rem;border:1px solid #48505c;border-radius:12px;background:#899bb414;display:grid;gap:.65rem}.suite-music-playlist-editor label{display:grid;gap:.4rem}.suite-music-playlist-editor input{box-sizing:border-box;width:100%;max-width:36rem;padding:.65rem;font:inherit;color:inherit;background:var(--surface,#182333);border:1px solid #48505c;border-radius:8px}'+
        '.suite-music-playlist-choices{display:flex;flex-wrap:wrap;gap:.4rem}.suite-music-playlist-editor .suite-music-controls{margin:0}.suite-music .suite-music-favorite{font-size:1.25rem;line-height:1;min-width:2.5rem;padding:.55rem;border-color:transparent;background:transparent}.suite-music .suite-music-favorite[aria-pressed=true]{color:#ff879d}.suite-music .suite-music-playlist-card{min-width:0;display:grid;gap:.5rem;padding:.75rem;border:1px solid #899bb429;border-radius:12px;background:#899bb40c}.suite-music-playlist-card>button:first-child{display:grid;grid-template-columns:2.6rem minmax(0,1fr);align-items:center;text-align:left;gap:.65rem;border:0;border-radius:8px;background:transparent}.suite-music-playlist-icon{font-size:1.5rem;color:#79ceda;text-align:center}.suite-music-rows[data-layout=playlists]{grid-template-columns:repeat(auto-fill,minmax(min(100%,240px),1fr))}'+
        '.suite-music-edit-status{margin:.5rem 0;overflow-wrap:anywhere}.suite-music-edit-status:empty{display:none}'+
        '.suite-music-page-label{align-self:center;opacity:.8;padding:.35rem}.suite-music-pages{justify-content:center}'+
        '@media(max-width:600px){.suite-music-rows[data-layout=albums]{grid-template-columns:repeat(2,minmax(0,1fr));gap:.55rem}.suite-music-album-card{padding:.45rem}.suite-music-album-header{gap:.65rem;padding:.65rem}.suite-music-search{max-width:none}.suite-music-row[data-layout=track]>button:first-child{min-width:0}.suite-music-row[data-layout=track]{gap:.25rem}}'+
        '.suite-music[data-music-view=cover] .suite-music-player,.suite-music[data-music-view=lyrics] .suite-music-player{grid-template-columns:minmax(0,1fr);padding:1rem;background:#899bb40c;border:1px solid #899bb429;border-radius:16px}'+
        '.suite-music[data-music-view=cover] .suite-music-player .suite-music-cover,.suite-music[data-music-view=lyrics] .suite-music-player .suite-music-cover{max-width:420px;justify-self:center;grid-row:1}'+
        '.suite-music[data-music-view=cover] .suite-music-player h3,.suite-music[data-music-view=lyrics] .suite-music-player h3{font-size:clamp(1.5rem,3vw,2.4rem);overflow-wrap:anywhere}'+
        '.suite-music[data-music-view=lyrics] .suite-music-rows{padding:1rem;border:1px solid #899bb429;border-radius:14px;background:#899bb40c;gap:.45rem}.suite-music-lyric-line{margin:.25rem 0;padding:.6rem .75rem;line-height:1.55;font-size:clamp(1.05rem,2vw,1.35rem);opacity:.74;white-space:pre-wrap;overflow-wrap:anywhere}.suite-music-lyric-line[aria-current=true]{opacity:1;color:#e3fbff;background:#244759;border-radius:8px}'+
        '@media(min-width:950px){.suite-music[data-music-view=lyrics]{display:grid;grid-template-columns:minmax(0,1fr) minmax(0,1fr);gap:.65rem 1.2rem;align-items:start}.suite-music[data-music-view=lyrics]>*{grid-column:1/-1}.suite-music[data-music-view=lyrics]>.suite-music-player{grid-column:1;grid-row:4/8}.suite-music[data-music-view=lyrics]>.suite-music-lyrics-heading,.suite-music[data-music-view=lyrics]>.suite-music-status,.suite-music[data-music-view=lyrics] .suite-music-rows,.suite-music[data-music-view=lyrics]>.suite-music-pages{grid-column:2}.suite-music[data-music-view=lyrics]>.suite-music-lyrics-heading{grid-row:4}.suite-music[data-music-view=lyrics]>.suite-music-status{grid-row:5}.suite-music[data-music-view=lyrics] .suite-music-rows{grid-row:6}.suite-music[data-music-view=lyrics]>.suite-music-pages{grid-row:7}}'+
        '.suite-music-rows{display:grid;gap:.5rem}.suite-music-row{display:flex;flex-wrap:wrap;gap:.5rem;align-items:center}'+
        '.suite-music-row>button:first-child{flex:1;text-align:left;border-radius:8px;min-width:10rem}'+
        '.suite-music-row-actions summary{cursor:pointer;list-style:none;padding:.45rem .8rem;border-radius:8px;background:#262b34}.suite-music-row-actions summary::-webkit-details-marker{display:none}.suite-music-row-actions[open]{flex-basis:100%}.suite-music-row-actions button{margin:.25rem}'+
        '.suite-music-player .suite-music-close{position:absolute;top:0;right:0;font-size:1.25rem;padding:.2rem .65rem}'+
        '.suite-music-browser{padding:.75rem;border:1px solid #48505c;border-radius:14px;margin:.75rem 0}'+
        '.suite-music-browser audio{display:block;width:100%;margin:.5rem 0}.suite-music-browser-queue{display:grid;gap:.2rem}'+
        '.suite-music-queue-header,.suite-music-queue-pages{display:flex;align-items:center;justify-content:space-between;gap:.5rem}.suite-music-queue-pages{margin:.5rem 0;font-size:.8rem}'+
        '.suite-music .suite-music-queue-entry{display:grid;grid-template-columns:1.75rem minmax(0,1fr) 3rem;align-items:center;gap:.5rem;width:100%;min-width:0;text-align:left;border-radius:8px;padding:.5rem;background:transparent}.suite-music-queue-info{display:grid;min-width:0}.suite-music-queue-title,.suite-music-queue-artist{overflow:hidden;text-overflow:ellipsis;white-space:nowrap}.suite-music-queue-artist,.suite-music-queue-position,.suite-music-queue-duration{opacity:.75;font-size:.8rem}.suite-music-queue-duration{text-align:right;font-variant-numeric:tabular-nums}'+
        '.suite-music-browser-cover{max-width:180px;display:block;margin:.5rem 0}'+
        '.suite-music-browser-queue button[aria-current=true]{border-color:#40d8e9}'+
        '.suite-music-status{min-height:1.4em}.suite-music [hidden]{display:none!important}'+
        '@media(max-width:600px){.suite-music-player{grid-template-columns:minmax(0,1fr) 100px}.suite-music-replay-controls{grid-template-columns:repeat(3,minmax(0,1fr))}.suite-music{padding:.5rem}}'+
        '.suite-music[data-music-view]{container-type:inline-size;container-name:music-library}.suite-music[data-music-view]>*{min-width:0}.suite-music-item-title{white-space:normal;overflow-wrap:anywhere;display:-webkit-box;-webkit-box-orient:vertical;-webkit-line-clamp:2}.suite-music-track-main .suite-music-item-subtitle{white-space:normal;overflow-wrap:anywhere}.suite-music-row-actions{min-width:0}.suite-music-row-actions[open]{max-width:100%;overflow-wrap:anywhere}.suite-music-playlist-choices button{max-width:100%;overflow-wrap:anywhere}.suite-music-player>div{min-width:0;overflow-wrap:anywhere}'+
        '@container music-library (max-width:700px){.suite-music-rows[data-layout=albums]{grid-template-columns:repeat(auto-fill,minmax(min(100%,145px),1fr));gap:.6rem}.suite-music-row[data-layout=track]>button:first-child{flex-basis:100%}.suite-music-row[data-album-track=true]>.suite-music-item-actions{margin-left:0}.suite-music-replay-controls{grid-template-columns:repeat(3,minmax(0,1fr))}.suite-music-album-header{grid-template-columns:minmax(72px,28%) minmax(0,1fr);gap:.65rem}.suite-music nav button,.suite-music .suite-music-item-actions button{min-height:2.5rem}.suite-music .suite-music-row-actions summary{min-height:2.5rem;box-sizing:border-box}}'+
        '@container music-library (max-width:420px){.suite-music-rows[data-layout=albums]{grid-template-columns:repeat(2,minmax(0,1fr));gap:.45rem}.suite-music-album-card{padding:.4rem}.suite-music-album-card .suite-music-item-actions{gap:.2rem}.suite-music .suite-music-item-actions button{padding:.4rem .5rem}.suite-music-search input{padding:.55rem .65rem}.suite-music-search button{padding:.45rem .65rem}.suite-music-rows[data-layout=artists],.suite-music-rows[data-layout=playlists]{grid-template-columns:minmax(0,1fr)}.suite-music-row[data-album-track=true]>button:first-child{grid-template-columns:2.6rem minmax(0,1fr) 2.75rem;gap:.3rem}.suite-music-player{grid-template-columns:minmax(0,1fr)}.suite-music-player .suite-music-cover{max-width:260px;justify-self:center;grid-row:1}}';
      css.textContent+=
        '.suite-music-album-sort{display:flex;align-items:center;justify-content:flex-end;gap:.5rem;flex-wrap:wrap;margin:.35rem 0}.suite-music-album-sort select{font:inherit;color:inherit;background:#182333;border:1px solid #48505c;border-radius:8px;padding:.5rem;max-width:100%}'+
        '.suite-music-rows[data-layout=albums]{align-items:stretch}.suite-music-album-card{padding:.5rem;gap:.35rem}.suite-music-album-card>button:first-child{flex:1}.suite-music-album-card .suite-music-art-frame{width:100%;aspect-ratio:1/1;min-width:0}.suite-music-album-card .suite-music-cover{width:100%;height:100%;object-fit:contain;aspect-ratio:1/1}.suite-music-album-card .suite-music-item-title{min-height:2.4em;line-height:1.2}.suite-music-album-card .suite-music-item-subtitle{min-height:1.2em}.suite-music-album-card .suite-music-row-actions summary{padding:.35rem .55rem}.suite-music-album-card .suite-music-item-actions{margin-top:auto}'+
        '@container music-library (min-width:1280px){.suite-music-rows[data-layout=albums]{grid-template-columns:repeat(10,minmax(0,1fr));gap:.65rem}}'+
        '.suite-music-catalog-more{min-height:2rem;display:flex;align-items:center;justify-content:center;gap:.5rem}.suite-music-album-card .suite-music-row-actions[open]{flex-basis:auto}'+
        '.suite-music-album-sort label,.suite-music-album-views{display:flex;align-items:center;gap:.4rem}.suite-music-album-views button{border-radius:8px;min-width:2.5rem;padding:.45rem .65rem}.suite-music-album-views button[aria-pressed=true]{background:#244759;border-color:#69d5df}'+
        '.suite-music-rows[data-layout=albums][data-album-presentation=grid] .suite-music-album-card{display:grid;grid-template-columns:minmax(0,1fr) auto;align-content:stretch;grid-template-rows:1fr auto}.suite-music-rows[data-layout=albums][data-album-presentation=grid] .suite-music-album-card>button:first-child{grid-column:1/-1}.suite-music-rows[data-layout=albums][data-album-presentation=grid] .suite-music-album-card>.suite-music-item-actions{grid-column:1;align-self:end;flex-wrap:nowrap;gap:.2rem}.suite-music-rows[data-layout=albums][data-album-presentation=grid] .suite-music-album-card>.suite-music-item-actions button{min-width:0;padding:.4rem .3rem;white-space:nowrap}.suite-music-rows[data-layout=albums][data-album-presentation=grid] .suite-music-album-card>.suite-music-row-actions{grid-column:2;align-self:end}.suite-music-rows[data-layout=albums][data-album-presentation=grid] .suite-music-album-card>.suite-music-row-actions[open]{grid-column:1/-1}'+
        '.suite-music-rows[data-layout=albums][data-album-presentation=list]{grid-template-columns:minmax(0,1fr);gap:.35rem}.suite-music-rows[data-layout=albums][data-album-presentation=list] .suite-music-album-card{display:flex;flex-direction:row;align-items:center;flex-wrap:wrap;gap:.5rem}.suite-music-rows[data-layout=albums][data-album-presentation=list] .suite-music-album-card>button:first-child{display:grid;grid-template-columns:52px minmax(0,1fr);grid-template-rows:auto auto;align-items:center;flex:1;min-width:min(100%,14rem)}.suite-music-rows[data-layout=albums][data-album-presentation=list] .suite-music-art-frame{grid-row:1/3}.suite-music-rows[data-layout=albums][data-album-presentation=list] .suite-music-item-title,.suite-music-rows[data-layout=albums][data-album-presentation=list] .suite-music-item-subtitle{min-height:0}.suite-music-rows[data-layout=albums][data-album-presentation=list] .suite-music-item-actions{margin-top:0}.suite-music-rows[data-layout=albums][data-album-presentation=list] .suite-music-row-actions[open]{flex-basis:100%}'+
        '@container music-library (max-width:420px){.suite-music-rows[data-layout=albums][data-album-presentation=grid] .suite-music-album-card>.suite-music-item-actions{flex-wrap:wrap}.suite-music-album-sort{justify-content:flex-start}}';
      css.textContent+=
        '.suite-music [hidden]{display:none!important}.suite-music-artist-sidebar{float:left;width:clamp(13rem,23%,20rem);box-sizing:border-box;border:1px solid #899bb429;border-radius:12px;padding:.65rem;background:#899bb40c;margin:0 1rem 1rem 0}.suite-music-artist-sidebar h3{margin:.25rem 0 .65rem}.suite-music-artist-list{display:grid;gap:.2rem;max-height:65vh;overflow:auto;overscroll-behavior:contain}.suite-music-artist-list .suite-music-artist-card{padding:0;border:0;background:transparent}.suite-music-artist-list .suite-music-artist-card>button{width:100%;text-align:left;padding:.45rem;min-width:0}.suite-music-artist-list button[aria-current=true]{background:#244759;border-color:#69d5df}.suite-music-artist-filter{width:100%;box-sizing:border-box;background:#182333;color:inherit;border:1px solid #48505c;border-radius:8px;padding:.5rem;margin-bottom:.5rem;font:inherit}.suite-music[data-artist-split=true]>.suite-music-artist-header,.suite-music[data-artist-split=true]>h3,.suite-music[data-artist-split=true] .suite-music-rows,.suite-music[data-artist-split=true]>.suite-music-status,.suite-music[data-artist-split=true]>.suite-music-pages,.suite-music[data-artist-split=true]>.suite-music-catalog-more{margin-left:calc(clamp(13rem,23%,20rem) + 1rem)}.suite-music[data-artist-split=true]>details{clear:both}.suite-music[data-artist-split=true] .suite-music-rows[data-layout=albums]{grid-template-columns:repeat(auto-fill,minmax(min(100%,135px),1fr))}'+
        '.suite-music-rows[data-layout=genres]{grid-template-columns:repeat(auto-fill,minmax(min(100%,145px),1fr));gap:.65rem}.suite-music-genre-card{min-width:0}.suite-music-genre-card>button{display:flex;flex-direction:column;align-items:stretch;width:100%;padding:0;text-align:left;overflow:hidden;border:1px solid #899bb429;border-radius:12px;background:#899bb40c;color:inherit}.suite-music-genre-image{width:100%;aspect-ratio:16/9;object-fit:cover;display:block}.suite-music-genre-caption{display:grid;gap:.2rem;padding:.5rem .65rem;overflow-wrap:anywhere}.suite-music-genre-caption small{opacity:.8}'+
        '@container music-library (min-width:1280px){.suite-music-rows[data-layout=genres]{grid-template-columns:repeat(10,minmax(0,1fr))}}'+
        '.suite-music-track-columns,.suite-music-row[data-table-track=true]{display:grid;grid-template-columns:minmax(0,1fr) auto auto;gap:.45rem;align-items:center}.suite-music-track-columns{font-weight:600;background:#899bb414;border-radius:8px;padding:.55rem .65rem}.suite-music-track-columns>div,.suite-music-row[data-table-track=true]>button:first-child{display:grid;grid-template-columns:2rem minmax(0,2fr) minmax(0,1.3fr) minmax(0,1.5fr) 3.2rem 3.8rem;align-items:center;gap:.5rem;width:100%;text-align:left;min-width:0}.suite-music-row[data-table-track=true]{padding:.25rem .5rem;min-height:2.6rem;gap:.35rem}.suite-music-row[data-table-track=true]>button:first-child{background:transparent;border:0;padding:.3rem;flex:none}.suite-music-track-columns>span{width:10rem;text-align:right}.suite-music-table-cell{min-width:0;overflow:hidden;text-overflow:ellipsis;white-space:nowrap;font-size:.88rem}.suite-music-table-cell[data-col=duration],.suite-music-table-cell[data-col=number]{font-variant-numeric:tabular-nums}.suite-music-row[data-table-track=true]>.suite-music-item-actions{flex-wrap:nowrap;gap:.25rem}.suite-music-row[data-table-track=true]>.suite-music-row-actions[open]{grid-column:1/-1}'+
        '@container music-library (max-width:760px){.suite-music-artist-sidebar{float:none;width:100%;margin:0 0 .75rem}.suite-music-artist-list{max-height:35vh}.suite-music[data-artist-split=true]>.suite-music-artist-header,.suite-music[data-artist-split=true]>h3,.suite-music[data-artist-split=true] .suite-music-rows,.suite-music[data-artist-split=true]>.suite-music-status,.suite-music[data-artist-split=true]>.suite-music-pages,.suite-music[data-artist-split=true]>.suite-music-catalog-more{margin-left:0}.suite-music-track-columns{display:none!important}.suite-music-row[data-table-track=true]>button:first-child{grid-template-columns:1.5rem minmax(0,1fr) 3rem}.suite-music-table-cell[data-col=artist],.suite-music-table-cell[data-col=album],.suite-music-table-cell[data-col=year]{display:none}.suite-music-row[data-table-track=true]{grid-template-columns:minmax(0,1fr) auto}.suite-music-row[data-table-track=true]>.suite-music-item-actions{grid-column:1/-1}.suite-music-rows[data-layout=genres]{grid-template-columns:repeat(2,minmax(0,1fr))}}';
      // Artist detail is deliberately independent of the ten-column library overview.
      css.textContent+=
        '.suite-music[data-artist-split=true]>.suite-music-artist-sidebar{width:clamp(14rem,23%,20rem);padding:.6rem;margin-right:1rem}.suite-music[data-artist-split=true]>.suite-music-artist-header,.suite-music[data-artist-split=true]>h3,.suite-music[data-artist-split=true] .suite-music-rows,.suite-music[data-artist-split=true]>.suite-music-status,.suite-music[data-artist-split=true]>.suite-music-pages,.suite-music[data-artist-split=true]>.suite-music-catalog-more{margin-left:calc(clamp(14rem,23%,20rem) + 1rem)}'+
        '.suite-music .suite-music-artist-list{gap:0;max-height:68vh;scrollbar-width:thin;padding-right:.2rem}.suite-music .suite-music-artist-list .suite-music-artist-card>button{display:grid;grid-template-columns:1.75rem minmax(0,1fr) auto;gap:.45rem;min-height:2.55rem;padding:.4rem .35rem;border:1px solid transparent;border-radius:7px;background:transparent}.suite-music .suite-music-artist-list .suite-music-artist-card>button:hover{background:#899bb414}.suite-music .suite-music-artist-list .suite-music-artist-card>button[aria-current=true]{background:#244759;border-color:#4699a8}.suite-music-artist-list .suite-music-artist-avatar{font-size:.72rem}.suite-music-artist-list .suite-music-item-title{font-size:.9rem;font-weight:550;display:block;white-space:normal;overflow-wrap:anywhere;line-height:1.3}.suite-music-artist-list .suite-music-artist-count{font-size:.75rem;opacity:.72;font-variant-numeric:tabular-nums;white-space:nowrap}'+
        '.suite-music[data-artist-split=true]>.suite-music-artist-header{grid-template-columns:3rem minmax(0,1fr);gap:.8rem;margin-top:0;margin-bottom:.75rem;padding:.65rem .85rem;border-radius:12px;background:#899bb40c}.suite-music[data-artist-split=true]>.suite-music-artist-header h3{font-size:clamp(1.25rem,2vw,1.75rem);margin:0 0 .25rem;line-height:1.25}.suite-music[data-artist-split=true]>.suite-music-artist-header .suite-music-artist-avatar{font-size:1.15rem}.suite-music-artist-header .suite-music-artist-type{display:none}.suite-music-artist-summary{display:flex;flex-wrap:wrap;align-items:center;gap:.35rem .85rem}.suite-music-artist-album-count{font-size:.85rem;opacity:.8}'+
        '.suite-music[data-artist-split=true] .suite-music-rows[data-layout=albums]{grid-template-columns:repeat(auto-fill,minmax(min(100%,190px),1fr));gap:.8rem;align-items:stretch}.suite-music[data-artist-split=true] .suite-music-rows[data-layout=albums]>.suite-music-album-card{width:100%;max-width:250px;box-sizing:border-box;justify-self:start;padding:.55rem}.suite-music[data-artist-split=true] .suite-music-rows[data-layout=albums] .suite-music-item-title{font-size:.95rem;min-height:0;line-height:1.3;display:block;white-space:normal;overflow-wrap:anywhere}.suite-music[data-artist-split=true] .suite-music-rows[data-layout=albums] .suite-music-item-subtitle{font-size:.83rem}.suite-music[data-artist-split=true]>.suite-music-status:empty{display:none}'+
        '@container music-library (max-width:760px){.suite-music[data-artist-split=true]>.suite-music-artist-sidebar{float:none;width:100%;margin:0 0 .75rem}.suite-music .suite-music-artist-list{max-height:35vh}.suite-music[data-artist-split=true]>.suite-music-artist-header,.suite-music[data-artist-split=true]>h3,.suite-music[data-artist-split=true] .suite-music-rows,.suite-music[data-artist-split=true]>.suite-music-status,.suite-music[data-artist-split=true]>.suite-music-pages,.suite-music[data-artist-split=true]>.suite-music-catalog-more{margin-left:0}.suite-music[data-artist-split=true] .suite-music-rows[data-layout=albums]{grid-template-columns:repeat(auto-fill,minmax(min(100%,145px),1fr));gap:.55rem}}';
      css.textContent+=
        '.suite-music-discography-body{display:contents}.suite-music[data-artist-tracks=true]>.suite-music-discography-body{display:grid;grid-template-columns:minmax(155px,clamp(170px,25%,250px)) minmax(0,1fr);align-items:start;gap:1rem;margin-left:calc(clamp(14rem,23%,20rem) + 1rem)}.suite-music[data-artist-tracks=true] .suite-music-discography-body>.suite-music-rows[data-layout=albums]{margin:0;grid-template-columns:minmax(0,1fr);align-content:start;max-height:68vh;overflow:auto;overscroll-behavior:contain;scrollbar-width:thin;padding:.1rem .25rem .4rem .1rem}.suite-music[data-artist-tracks=true] .suite-music-discography-body .suite-music-album-card{max-width:none;align-self:start;grid-template-rows:auto auto}.suite-music-discography-body .suite-music-album-card[data-preview=true]{border-color:#4699a8}.suite-music-discography-body .suite-music-album-card[data-pinned=true]{box-shadow:inset 0 0 0 1px #69d5df}.suite-music-artist-tracks{min-width:0;padding:.85rem;border:1px solid #899bb429;border-radius:12px;background:#899bb40c}.suite-music-artist-track-header{display:flex;align-items:center;gap:.7rem;flex-wrap:wrap;margin:0 0 .65rem}.suite-music-artist-track-header>div:first-child{min-width:0;flex:1}.suite-music-artist-track-header h3{margin:0 0 .25rem;font-size:1.3rem;overflow-wrap:anywhere}.suite-music-artist-track-meta,.suite-music-artist-track-hint{font-size:.8rem;opacity:.8;margin:.25rem 0}.suite-music-artist-track-status:empty{display:none}.suite-music-artist-track-table{display:grid;gap:0;max-height:68vh;overflow:auto;scrollbar-width:thin}.suite-music-artist-track-line{display:grid;grid-template-columns:minmax(0,1fr) auto;align-items:center;gap:.45rem;border-bottom:1px solid #899bb429;padding:.2rem .35rem;min-height:2.25rem}.suite-music-artist-track-line:nth-child(even){background:#899bb40a}.suite-music-artist-track-line>button:first-child,.suite-music-artist-track-columns{display:grid;grid-template-columns:1.65rem minmax(0,1fr) 3rem;gap:.45rem;align-items:center;min-width:0;text-align:left}.suite-music .suite-music-artist-track-line>button:first-child{padding:.35rem .15rem;border:0;border-radius:5px;background:transparent}.suite-music-artist-track-line>button:first-child:hover{background:#899bb414}.suite-music-artist-track-line .suite-music-item-title{font-size:.88rem;min-width:0;line-height:1.3}.suite-music-artist-track-columns{font-size:.8rem;opacity:.75;padding:.35rem .5rem;border-bottom:1px solid #899bb429;margin-right:8.5rem}.suite-music-artist-track-line .suite-music-item-actions{flex-wrap:nowrap;gap:.25rem}.suite-music .suite-music-artist-track-line .suite-music-item-actions button{padding:.3rem .45rem;font-size:.8rem;white-space:nowrap}.suite-music-artist-track-line .suite-music-row-actions[open]{flex-basis:auto}.suite-music-artist-track-line .suite-music-row-actions summary{padding:.25rem .4rem}.suite-music-artist-track-line .suite-music-row-actions[open]{grid-column:1/-1}.suite-music-artist-track-actions{display:flex;gap:.25rem;align-items:center;flex-wrap:wrap}'+
        '@container music-library (max-width:1000px){.suite-music[data-artist-tracks=true]>.suite-music-discography-body{grid-template-columns:minmax(0,1fr)}.suite-music[data-artist-tracks=true] .suite-music-discography-body>.suite-music-rows[data-layout=albums]{grid-template-columns:repeat(auto-fill,minmax(min(100%,145px),1fr));max-height:none;overflow:visible}.suite-music-artist-track-table{max-height:none}}'+
        '@container music-library (max-width:760px){.suite-music[data-artist-tracks=true]>.suite-music-discography-body{margin-left:0}.suite-music-artist-track-line{grid-template-columns:minmax(0,1fr)}.suite-music-artist-track-columns{margin-right:0}.suite-music-artist-track-line .suite-music-item-actions{flex-wrap:wrap}.suite-music-artist-track-line .suite-music-artist-track-actions{justify-content:flex-end}}';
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
    const scanPanel=node('details'),scanStatus=node('p','');
    scanStatus.setAttribute('role','status');
    if(features.scan===true){
      scanPanel.append(node('summary',word('Bibliothek verwalten','Manage library')),scanStatus);
      const scanControls=node('div',undefined,'suite-music-controls');
      button(scanControls,word('Bibliothek aktualisieren','Update library'),()=>command('scanMusic',{action:'incremental'}));
      button(scanControls,word('Vollständiger Scan','Full scan'),()=>command('scanMusic',{action:'full'}));
      button(scanControls,word('Scan abbrechen','Cancel scan'),()=>command('scanMusic',{action:'cancel'}));
      scanPanel.appendChild(scanControls);
    }
    const nav=node('nav'),search=node('form',undefined,'suite-music-search'),input=node('input');input.type='search';
    const navigation=[];nav.setAttribute('aria-label',word('Musikbibliothek','Music library'));
    input.placeholder=word('Musik suchen','Search music');input.setAttribute('aria-label',input.placeholder);
    const submit=node('button',word('Suchen','Search'));submit.type='submit';search.append(input,submit);
    const heading=node('h3'),status=node('p','','suite-music-status'),rows=node('div',undefined,'suite-music-rows'),pages=node('div',undefined,'suite-music-pages');
    const albumSortBox=node('div',undefined,'suite-music-album-sort'),albumSort=node('select');
    const sortLabel=node('label');sortLabel.append(node('span',word('Sortieren:','Sort by:')),albumSort);
    albumSortBox.appendChild(sortLabel);
    let albumPresentation='grid';
    const albumViews=node('div',undefined,'suite-music-album-views');albumViews.setAttribute('role','group');albumViews.setAttribute('aria-label',word('Albumansicht','Album view'));
    const gridView=button(albumViews,'▦',()=>setAlbumPresentation('grid')),listView=button(albumViews,'☰',()=>setAlbumPresentation('list'));
    gridView.setAttribute('aria-label',word('Kachelansicht','Grid view'));gridView.title=word('Kachelansicht','Grid view');
    listView.setAttribute('aria-label',word('Listenansicht','List view'));listView.title=word('Listenansicht','List view');
    function setAlbumPresentation(value){
      albumPresentation=value;rows.dataset.albumPresentation=value;
      gridView.setAttribute('aria-pressed',String(value==='grid'));listView.setAttribute('aria-pressed',String(value==='list'));
    }
    albumSortBox.append(node('span',word('Anzeige:','View:')),albumViews);
    setAlbumPresentation('grid');
    albumSort.setAttribute('aria-label',word('Alben sortieren','Sort albums'));
    for(const [value,de,english] of [['albumAsc','Album (A–Z)','Album (A–Z)'],['albumDesc','Album (Z–A)','Album (Z–A)'],['artistAsc','Interpret (A–Z)','Artist (A–Z)'],['artistDesc','Interpret (Z–A)','Artist (Z–A)'],['countDesc','Titelanzahl (absteigend)','Track count (descending)']]){
      const opt=node('option',word(de,english));opt.value=value;albumSort.appendChild(opt);
    }
    albumSort.value='albumAsc';albumSortBox.hidden=true;
    albumSort.addEventListener('change',()=>{if(albumOverview())navigate({...route,offset:0,albumSort:albumSort.value});});
    const catalogMore=node('div',undefined,'suite-music-catalog-more');catalogMore.hidden=true;
    const catalogCount=node('span',''),loadMore=button(catalogMore,word('Weitere laden','Load more'),()=>nextCatalogPage());
    catalogMore.appendChild(catalogCount);
    let moreObserver=null,browseMore=false,browseCount=0,sortResult=null;
    function continuous(){return route.kind==='albums'&&!route.artistItem&&!route.genreContext||route.kind==='tracks'&&!route.query.albumId&&!route.query.playlistId;}
    function albumOverview(){return route.kind==='albums'&&!route.artistItem&&!route.genreContext;}
    function wholeMetadata(request){return request.kind==='artists'||request.kind==='genres'||request.kind==='albums'&&!!request.artistItem;}
    function artistSplit(){return route.kind==='artists'||route.kind==='albums'&&!!route.artistItem;}
    const artistSidebar=node('aside',undefined,'suite-music-artist-sidebar'),artistList=node('div',undefined,'suite-music-artist-list'),artistFilter=node('input');
    const artistListTitle=node('h3',word('Interpreten','Artists'));
    artistSidebar.hidden=true;artistFilter.type='search';artistFilter.className='suite-music-artist-filter';artistFilter.placeholder=word('Interpreten suchen …','Search artists …');artistFilter.setAttribute('aria-label',artistFilter.placeholder);
    artistSidebar.append(artistListTitle,artistFilter,artistList);
    let artistScope=null;
    function filterArtists(){const q=String(artistFilter.value||'').trim().toLocaleLowerCase();for(const row of artistList.children)row.hidden=!!q&&!String(row.dataset.artistName||'').toLocaleLowerCase().includes(q);}
    artistFilter.addEventListener('input',filterArtists);
    const trackColumns=node('div',undefined,'suite-music-track-columns'),trackColumnNames=node('div');
    for(const text of ['#',word('Titel','Title'),word('Interpret','Artist'),word('Album','Album'),word('Jahr','Year'),word('Dauer','Duration')])trackColumnNames.appendChild(node('span',text));
    trackColumns.append(trackColumnNames,node('span',word('Aktionen','Actions')));trackColumns.hidden=true;
    function genrePicture(name){
      const key=String(name||'').toLowerCase().replace(/[^a-zäöü]/g,'');
      const themes=[
        [/alternative|indie/,'#263f68','#aa6375','<path d="M0 85L58 29l40 38 38-42 64 60V112H0" fill="#192943"/><circle cx="142" cy="33" r="20" fill="#e2aa91"/>'],
        [/arbeiter|folk|country|singer/,'#583b29','#c69b58','<path d="M0 82Q60 57 112 78T200 70V112H0" fill="#584936"/><g transform="rotate(-32 104 56)"><ellipse cx="92" cy="70" rx="28" ry="33" fill="#d2a261"/><circle cx="92" cy="64" r="9" fill="#362d29"/><rect x="88" y="12" width="8" height="51" rx="3" fill="#e5c28a"/><path d="M90 13V90M94 13V90" stroke="#67472f"/></g>'],
        [/dancehall|reggae|dub|ska/,'#243b33','#aa8a46','<path d="M0 28H200V49H0M0 74H200V95H0" stroke="#87523b" stroke-width="20"/><circle cx="100" cy="56" r="36" fill="#172b2a" stroke="#bca365" stroke-width="4"/><circle cx="100" cy="56" r="25" fill="#304845" stroke="#748472"/><circle cx="100" cy="56" r="10" fill="#d0aa61"/>'],
        [/dance|disco|house|trance|techno/,'#342958','#805b9c','<path d="M0 112L76 45M200 112L124 45M28 112L88 45M172 112L112 45" stroke="#a78bba" opacity=".6"/><circle cx="100" cy="36" r="26" fill="#b9a2c9"/><path d="M74 36H126M80 20H120M80 52H120M100 10V62M87 13Q75 36 87 59M113 13Q125 36 113 59" stroke="#5b5479" fill="none"/>'],
        [/electro|ambient|chill|newage/,'#163749','#508ea0','<path d="M0 56Q12 10 24 56T48 56T72 56T96 56T120 56T144 56T168 56T192 56" stroke="#93d0ce" stroke-width="3" fill="none"/><path d="M0 86H200M0 24H200" stroke="#91bfc3" opacity=".3"/>'],
        [/grunge|punk|metal|rock|blues/,'#303844','#875c54','<g transform="rotate(32 100 56)"><path d="M92 43Q57 19 68 58Q48 92 84 98Q119 114 124 78Q145 43 112 47L108 7H96Z" fill="#a9a6a2" stroke="#141a20" stroke-width="4"/><rect x="97" y="9" width="9" height="70" fill="#39404a"/><path d="M100 10V86M104 10V86" stroke="#d4c6a9"/><rect x="85" y="68" width="27" height="9" rx="2" fill="#202830"/></g>'],
        [/hiphop|rap|funk/,'#343647','#91664a','<rect x="31" y="35" width="138" height="61" rx="7" fill="#262b34" stroke="#8b8b8a" stroke-width="3"/><rect x="69" y="21" width="62" height="13" rx="5" fill="none" stroke="#a5a1a0" stroke-width="4"/><circle cx="59" cy="68" r="22" fill="#161c27" stroke="#9e9286"/><circle cx="141" cy="68" r="22" fill="#161c27" stroke="#9e9286"/><rect x="83" y="53" width="34" height="28" rx="3" fill="#ac8d60"/>'],
        [/hörspiel|hoerspiel|audio|podcast/,'#293b55','#5e829e','<path d="M60 67V49a40 40 0 0180 0v18" fill="none" stroke="#cad6e4" stroke-width="9"/><rect x="51" y="56" width="22" height="35" rx="8" fill="#9cb1c6"/><rect x="127" y="56" width="22" height="35" rx="8" fill="#9cb1c6"/><path d="M140 90Q140 104 105 104" stroke="#cad6e4" stroke-width="4" fill="none"/>'],
        [/jazz|soul|rnb|pop|vocal/,'#4e3546','#ba8054','<g transform="rotate(18 100 56)"><rect x="80" y="13" width="40" height="62" rx="20" fill="#d4b28b"/><path d="M85 24H115M82 34H118M82 44H118M85 54H115" stroke="#4d4140" stroke-width="4"/><path d="M73 53V60a27 27 0 0054 0v-7M100 87v17M82 104h36" fill="none" stroke="#d0b59c" stroke-width="5"/></g>'],
        [/klassik|classic|orches/,'#493843','#a58162','<path d="M25 94V25H175V94M48 94V25M74 94V25M100 94V25M126 94V25M152 94V25" stroke="#d0a97b" stroke-width="7" fill="none"/><path d="M15 22H185M15 98H185" stroke="#e0be90" stroke-width="6"/>'],
        [/soundtrack|film/,'#29323d','#7a8998','<rect x="49" y="40" width="102" height="59" rx="5" fill="#1e2630" stroke="#b0bfce" stroke-width="3"/><path d="M49 40L42 18l102-13 7 22Z" fill="#a5b1bd"/><path d="M55 16L70 37M84 12L99 33M113 8L128 29" stroke="#26303c" stroke-width="10"/><path d="M65 62H135M65 78H113" stroke="#7d8c9c" stroke-width="3"/>']
      ];
      const chosen=themes.find(t=>t[0].test(key))||[null,'#273b50','#61798a','<circle cx="100" cy="56" r="39" fill="#142331" stroke="#859aab" stroke-width="3"/><circle cx="100" cy="56" r="27" fill="none" stroke="#5d778b"/><circle cx="100" cy="56" r="15" fill="#778b9c"/><circle cx="100" cy="56" r="4" fill="#172632"/>'];
      const svg='<svg xmlns="http://www.w3.org/2000/svg" width="200" height="112" viewBox="0 0 200 112"><defs><linearGradient id="g" x2="1" y2="1"><stop stop-color="'+chosen[1]+'"/><stop offset="1" stop-color="'+chosen[2]+'"/></linearGradient></defs><rect width="200" height="112" fill="url(#g)"/>'+chosen[3]+'</svg>';
      return 'data:image/svg+xml,'+encodeURIComponent(svg);
    }
    function clearMore(){
      if(moreObserver)moreObserver.disconnect();moreObserver=null;catalogMore.hidden=true;
      browseMore=false;browseCount=0;sortResult=null;
    }
    function nextCatalogPage(){
      if(disposed||busy||!continuous()||!page||!page.more||browseMore)return;
      browseMore=true;route={...route,offset:route.offset+(sortResult?100:12)};++revision;
      loadMore.disabled=true;refresh(false,true);
    }
    function showMore(data){
      catalogMore.hidden=false;loadMore.hidden=!data.more;loadMore.disabled=false;
      catalogCount.textContent=browseCount+' '+(route.kind==='tracks'?word('Titel geladen','tracks loaded'):word('Alben geladen','albums loaded'));
      if(moreObserver)moreObserver.disconnect();moreObserver=null;
      if(data.more&&typeof global.IntersectionObserver==='function'){
        loadMore.hidden=true;
        moreObserver=new global.IntersectionObserver(entries=>{
          if(entries.some(entry=>entry.isIntersecting))nextCatalogPage();
        },{rootMargin:'240px'});
        moreObserver.observe(catalogMore);
      }
    }
    async function readWholeMetadata(request,current){
      const items=[],seen=new Set();let offset=0;
      while(current()){
        const data=await readCatalog(backendId,current,()=>api.getMusicCatalog(request.kind,opts({...request.query,offset,limit:12})));
        if(!current()||!data)return null;
        const part=data.items||[];
        for(const item of part){
          const key=item.albumId||JSON.stringify([item.title,item.albumArtist,item.artworkTrackId]);
          if(!seen.has(key)){seen.add(key);items.push(item);}
        }
        if(!data.more)return {items,more:false};
        if(!part.length)throw Error(word('Unvollständige Bibliotheksliste','Incomplete library list'));
        offset+=12;
      }
      return null;
    }
    async function readSortedAlbums(request,current){
      // Explicit alternate sort only; read bounded native metadata pages,
      // never request artwork or change the native playback queue.
      const items=[],seen=new Set();let offset=0;
      const sort=request.albumSort||'albumAsc';
      while(current()){
        const data=await readCatalog(backendId,current,()=>api.getMusicCatalog('albums',opts({...request.query,offset,limit:12})));
        if(!current()||!data)return null;
        const part=data.items||[];
        for(const item of part){
          const key=item.albumId||JSON.stringify([item.title,item.albumArtist,item.artworkTrackId]);
          if(seen.has(key))throw Error(word('Bibliothek geändert – bitte erneut sortieren','Library changed – sort again'));
          seen.add(key);items.push(item);
        }
        if(!data.more)break;
        if(!part.length)throw Error(word('Unvollständige Albumliste','Incomplete album list'));
        offset+=12;status.textContent=items.length+' '+word('Alben für Sortierung geladen …','albums loaded for sorting …');
      }
      if(!current())return null;
      const cmp=(a,b)=>String(a||'').localeCompare(String(b||''),en?'en':'de',{sensitivity:'base',numeric:true});
      const title=(a,b)=>cmp(a.title,b.title)||cmp(a.albumArtist,b.albumArtist)||cmp(a.albumId,b.albumId);
      items.sort((a,b)=>sort==='albumDesc'?-title(a,b):
        sort==='artistAsc'?cmp(a.albumArtist,b.albumArtist)||title(a,b):
        sort==='artistDesc'?-cmp(a.albumArtist,b.albumArtist)||title(a,b):
        sort==='countDesc'?(Number(b.trackCount)||0)-(Number(a.trackCount)||0)||title(a,b):title(a,b));
      return items;
    }
    const genreTabs=node('div',undefined,'suite-music-controls suite-music-genre-tabs');
    genreTabs.hidden=true;genreTabs.setAttribute('aria-label',word('Genre-Ansichten','Genre views'));
    const artistHeader=node('section',undefined,'suite-music-artist-header'),artistAvatar=node('span',undefined,'suite-music-artist-avatar');
    artistAvatar.setAttribute('aria-hidden','true');
    const artistInfo=node('div'),artistTitle=node('h3'),artistMeta=node('p');
    const artistSummary=node('div',undefined,'suite-music-artist-summary'),artistAlbumCount=node('span','','suite-music-artist-album-count');
    artistSummary.append(artistMeta,artistAlbumCount);
    artistInfo.append(node('p',word('Interpret','Artist'),'suite-music-artist-type'),artistTitle,artistSummary);
    artistHeader.append(artistAvatar,artistInfo);artistHeader.hidden=true;
    function artistInitials(name){
      return String(name||'').trim().split(/\s+/u).filter(Boolean).slice(0,2).map(part=>Array.from(part)[0]).join('').toLocaleUpperCase()||'♫';
    }
    const albumHeader=node('section',undefined,'suite-music-album-header'),albumArt=node('div',undefined,'suite-music-art-frame');
    const albumPlaceholder=node('span','♫','suite-music-art-placeholder');
    albumPlaceholder.setAttribute('aria-hidden','true');
    let albumCover;
    function resetAlbumArtwork(){
      // Never change src on a possibly in-flight image: its completion
      // releases the shared artwork lane even after navigating away.
      const image=node('img',undefined,'suite-music-cover suite-music-album-preview');
      image.alt='';image.hidden=true;
      image.addEventListener('load',()=>{if(albumCover===image){image.hidden=false;albumPlaceholder.hidden=true;}});
      image.addEventListener('error',()=>{if(albumCover===image){image.hidden=true;albumPlaceholder.hidden=false;}});
      albumCover=image;albumPlaceholder.hidden=false;
      albumArt.replaceChildren(image,albumPlaceholder);
    }
    resetAlbumArtwork();
    const albumInfo=node('div'),albumTitle=node('h3'),albumMeta=node('p'),albumActions=node('div',undefined,'suite-music-item-actions');
    albumInfo.append(albumTitle,albumMeta,albumActions);albumHeader.append(albumArt,albumInfo);albumHeader.hidden=true;
    const albumTrackHeading=node('h3',word('Titel','Tracks'),'suite-music-album-track-heading');albumTrackHeading.hidden=true;
    const discographyBody=node('div',undefined,'suite-music-discography-body');
    const artistTracks=node('section',undefined,'suite-music-artist-tracks'),artistTrackHeader=node('div',undefined,'suite-music-artist-track-header');
    const artistTrackInfo=node('div'),artistTrackTitle=node('h3'),artistTrackMeta=node('p','','suite-music-artist-track-meta');
    const artistTrackActions=node('div',undefined,'suite-music-item-actions'),artistTrackHint=node('p','','suite-music-artist-track-hint');
    const artistTrackStatus=node('p','','suite-music-artist-track-status'),artistTrackTable=node('div',undefined,'suite-music-artist-track-table');
    artistTrackStatus.setAttribute('role','status');
    artistTrackInfo.append(artistTrackTitle,artistTrackMeta);artistTrackHeader.append(artistTrackInfo,artistTrackActions);
    const unpinAlbum=button(artistTrackHeader,word('Vorschau freigeben','Unlock preview'),()=>{
      pinnedAlbum=null;syncAlbumPreview();
    });unpinAlbum.hidden=true;
    const artistTrackColumns=node('div',undefined,'suite-music-artist-track-columns');
    artistTrackColumns.append(node('span','#'),node('span',word('Titel','Title')),node('span',word('Dauer','Duration')));
    artistTracks.append(artistTrackHeader,artistTrackHint,artistTrackStatus,artistTrackColumns,artistTrackTable);
    artistTracks.hidden=true;discographyBody.append(rows,artistTracks);
    let previewAlbumItem=null,pinnedAlbum=null,previewEpoch=0,previewTimer=null,previewLoading=false;
    const previewCache=new Map(),previewCards=new Map();
    function artistPreviewEnabled(){return route.kind==='albums'&&!!route.artistItem&&features.albumIdentity===true;}
    function cancelAlbumPreview(){
      ++previewEpoch;previewLoading=false;
      if(previewTimer!==null&&typeof global.clearTimeout==='function')global.clearTimeout(previewTimer);
      previewTimer=null;
    }
    function resetAlbumPreview(){
      cancelAlbumPreview();previewAlbumItem=null;pinnedAlbum=null;previewCache.clear();previewCards.clear();
      artistTrackTable.replaceChildren();artistTrackActions.replaceChildren();artistTrackStatus.textContent='';artistTrackTitle.textContent='';artistTrackMeta.textContent='';
      artistTracks.hidden=true;
    }
    function syncAlbumPreview(){
      for(const [id,card] of previewCards){
        card.row.dataset.preview=String(previewAlbumItem?.albumId===id);
        card.row.dataset.pinned=String(pinnedAlbum===id);
        card.primary.setAttribute('aria-pressed',String(pinnedAlbum===id));
      }
      unpinAlbum.hidden=!pinnedAlbum||previewCards.size<2;
      artistTrackHint.textContent=previewCards.size<2?'':pinnedAlbum?word('Album fixiert · Klick auf ein anderes Album wechselt die Titelliste.','Album pinned · Click another album to change tracks.'):word('Mouseover: Titelvorschau · Klick: Album fixieren','Hover: preview tracks · Click: pin album');
    }
    function renderArtistTracks(items){
      const album=previewAlbumItem;
      if(!album)return;
      const duration=items.every(item=>Number.isFinite(item.durationMs)&&item.durationMs>=0)?items.reduce((sum,item)=>sum+item.durationMs,0):null;
      artistTrackMeta.textContent=[album.albumArtist||album.artist,items.length+' '+word('Titel','tracks'),duration===null?'':clock(duration)].filter(Boolean).join(' · ');
      const children=[];
      for(const [index,item] of items.entries()){
        const row=node('div',undefined,'suite-music-artist-track-line');
        const primary=button(row,undefined,()=>{if(browserEnabled)playBrowser('tracks',item,false);else play('track',item.trackId);});
        primary.setAttribute('aria-label',word('Titel abspielen: ','Play track: ')+item.title);
        primary.disabled=!item.trackId||!browserEnabled&&features.catalogPlay!==true;
        const pos=Number.isInteger(item.number)&&item.number>0?item.number:index+1;
        const position=node('span',String(pos),'suite-music-track-position');
        if(Number.isInteger(item.disc)&&item.disc>0)position.title='Disc '+item.disc;
        primary.append(position,node('span',item.title,'suite-music-item-title'),node('span',clock(item.durationMs),'suite-music-track-duration'));
        const actions=node('div',undefined,'suite-music-artist-track-actions'),quick=node('div',undefined,'suite-music-item-actions');
        playbackActions(quick,'tracks',item);
        if(features.catalogEdit===true&&item.trackId){
          const favorite=button(quick,item.favorite?'♥':'♡',()=>command('editMusic',{action:'setFavorite',trackId:item.trackId,favorite:!item.favorite}));
          favorite.className='suite-music-favorite';favorite.setAttribute('aria-pressed',String(!!item.favorite));favorite.setAttribute('aria-label',word('Favorit umschalten','Toggle favorite'));
        }
        actions.appendChild(quick);
        const more=node('details',undefined,'suite-music-row-actions'),summary=node('summary','⋯');
        summary.setAttribute('aria-label',word('Weitere Aktionen','More actions')+': '+item.title);more.appendChild(summary);
        if(item.trackId&&browserEnabled)button(more,word('Hier einreihen','Queue here'),()=>playBrowser('tracks',item,true));
        if(item.trackId&&features.catalogPlay===true)button(more,word('Am TV einreihen','Queue on TV'),()=>play('track',item.trackId,true));
        if(item.trackId&&features.catalogEdit===true){const append=button(more,word('Zu Playlist hinzufügen','Add to playlist'),()=>beginPlaylistEdit('appendTrack',{trackId:item.trackId},item,append));}
        if(more.children.length>1)actions.appendChild(more);
        row.appendChild(actions);children.push(row);
      }
      artistTrackTable.replaceChildren(...children);artistTrackColumns.hidden=!children.length;
      artistTrackStatus.textContent=children.length?'':word('Keine Titel','No tracks');
    }
    async function readArtistTracks(album,epoch){
      previewTimer=null;const current=()=>!disposed&&artistPreviewEnabled()&&epoch===previewEpoch&&previewAlbumItem?.albumId===album.albumId;
      const items=[],seen=new Set();let offset=0;
      try{
        while(current()){
          const data=await readCatalog(backendId,current,()=>api.getMusicCatalog('tracks',opts({albumId:album.albumId,offset,limit:12})));
          if(!current()||!data)return;
          const part=data.items||[];
          for(const item of part){
            if(item.trackId&&seen.has(item.trackId))throw Error(word('Album wurde geändert – erneut auswählen','Album changed – select again'));
            if(item.trackId)seen.add(item.trackId);items.push(item);
          }
          if(!data.more)break;
          if(!part.length)throw Error(word('Unvollständige Titelliste','Incomplete track list'));
          offset+=12;
        }
        if(!current())return;
        if(previewCache.size>=8)previewCache.delete(previewCache.keys().next().value);
        previewCache.set(album.albumId,items);renderArtistTracks(items);
      }catch(e){
        if(!current()||revoked(e))return;
        artistTrackStatus.textContent=word('Titel konnten nicht geladen werden: ','Unable to load tracks: ')+errorText(e);
        button(artistTrackStatus,word('Erneut versuchen','Retry'),()=>selectArtistAlbum(album,false,false,true));
      }finally{if(current())previewLoading=false;}
    }
    function selectArtistAlbum(album,pin=false,hover=false,force=false){
      if(!artistPreviewEnabled()||!album?.albumId||hover&&pinnedAlbum)return;
      if(pin)pinnedAlbum=album.albumId;
      const same=previewAlbumItem?.albumId===album.albumId;
      if(same&&!force&&(previewLoading||previewCache.has(album.albumId))){syncAlbumPreview();return;}
      cancelAlbumPreview();previewAlbumItem=album;artistTracks.hidden=false;syncAlbumPreview();
      artistTrackTitle.textContent=album.title;
      artistTrackMeta.textContent=[album.albumArtist||album.artist,Number.isFinite(album.trackCount)?album.trackCount+' '+word('Titel','tracks'):''].filter(Boolean).join(' · ');
      artistTrackActions.replaceChildren();playbackActions(artistTrackActions,'albums',album);
      // Do not display another album's tracks while a new preview is loading.
      if(!same){artistTrackTable.replaceChildren();artistTrackColumns.hidden=true;}
      artistTrackStatus.replaceChildren();
      if(previewCache.has(album.albumId)&&!force){renderArtistTracks(previewCache.get(album.albumId));return;}
      artistTrackStatus.textContent=word('Titel werden geladen …','Loading tracks …');previewLoading=true;
      const epoch=previewEpoch;
      if(hover&&typeof global.setTimeout==='function')previewTimer=global.setTimeout(()=>void readArtistTracks(album,epoch),150);
      else void readArtistTracks(album,epoch);
    }
    function invalidateArtistTracks(){
      previewCache.clear();cancelAlbumPreview();
      if(previewAlbumItem&&artistPreviewEnabled())selectArtistAlbum(previewAlbumItem,false,false,true);
    }
    const playlistTools=node('div',undefined,'suite-music-controls');
    const createPlaylist=button(playlistTools,word('Neue Playlist','New playlist'),()=>beginPlaylistEdit('createPlaylist',{},null,createPlaylist));
    playlistTools.hidden=true;
    const playlistEditor=node('form',undefined,'suite-music-playlist-editor'),playlistHeading=node('h3'),playlistName=node('input');
    const nameLabel=node('label',word('Playlistname','Playlist name'));
    playlistName.type='text';playlistName.setAttribute('aria-label',nameLabel.textContent);
    nameLabel.appendChild(playlistName);
    const playlistChoices=node('div',undefined,'suite-music-playlist-choices'),playlistChoiceStatus=node('p','');
    playlistChoiceStatus.setAttribute('role','status');
    const editorActions=node('div',undefined,'suite-music-controls'),savePlaylist=node('button',word('Speichern','Save'));
    savePlaylist.type='submit';editorActions.appendChild(savePlaylist);
    button(editorActions,word('Abbrechen','Cancel'),()=>closePlaylistEdit(true));
    playlistEditor.append(playlistHeading,nameLabel,playlistChoices,playlistChoiceStatus,editorActions);
    playlistEditor.hidden=true;
    const editStatus=node('p','','suite-music-edit-status');editStatus.setAttribute('role','status');
    let playlistEdit=null,playlistEditEpoch=0;
    playlistEditor.addEventListener('submit',async e=>{
      e.preventDefault();const edit=playlistEdit;if(!edit||mutationBusy)return;
      const name=String(playlistName.value||'');
      if(!name.trim()){playlistChoiceStatus.textContent=word('Playlistname fehlt','Enter a playlist name');playlistName.focus();return;}
      if(await command('editMusic',{action:edit.action,...edit.fields,name})&&playlistEdit===edit)closePlaylistEdit(true);
    });
    const ownsBrowser=!options.browserOwner;
    const browserOwner=options.browserOwner||createBrowserOwner(host,options);
    const browserEnabled=browserOwner.enabled,playBrowser=browserOwner.play;
    status.setAttribute('role','status');root.append(node('h2',word('Musik','Music')),player,...(browserEnabled&&ownsBrowser?[browserOwner.panel]:[]),nav,search,genreTabs,artistSidebar,artistHeader,heading,albumSortBox,albumHeader,albumTrackHeading,playlistTools,playlistEditor,editStatus,status,trackColumns,discographyBody,pages,catalogMore);
    if(features.scan===true)root.appendChild(scanPanel);
    host.replaceChildren(root);
    let disposed=false,source=null,busy=false,pendingPlayback=false,pendingPage=false,mutationBusy=false;
    let playback=null,route={kind:features.catalog===true?'albums':features.queue===true?'queue':features.lyrics===true?'lyrics':'player',query:{},label:features.catalog===true?word('Alben','Albums'):features.queue===true?word('Warteschlange','Queue'):features.lyrics===true?word('Songtexte','Lyrics'):word('Wiedergabe','Playback'),offset:0},revision=0,page=null,history=[],lastArtwork='',lastAlbumArtwork='',pageStale=false;
    let paintedPage='',libraryCoverObserver=null;
    const libraryDemand=new Map();let libraryArtworkController=null;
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
    function clearLibraryArtwork(){
      if(libraryCoverObserver)libraryCoverObserver.disconnect();
      libraryCoverObserver=null;libraryDemand.clear();
    }
    function requestLibraryArtwork(frame,img,id){
      if(features.artwork!==true||!id)return;
      const url=api.musicArtworkUrl(opts({trackId:id}));
      img.decoding='async';img.fetchPriority='low';
      const demand={frame,img,url,visible:false};
      const current=()=>!disposed&&root.contains(frame)&&libraryDemand.get(frame)===demand&&demand.visible;
      function start(){
        if(!current())return null;
        libraryDemand.delete(frame);if(libraryCoverObserver)libraryCoverObserver.unobserve(frame);
        return new Promise(resolve=>{
          let settled=false;const finish=()=>{if(!settled){settled=true;resolve();}};
          img.addEventListener('load',finish,{once:true});img.addEventListener('error',finish,{once:true});
          img.loading='eager';img.src=url;
        });
      }
      demand.start=start;libraryDemand.set(frame,demand);
      if(typeof global.IntersectionObserver!=='function'){
        // Bounded page, legacy browser fallback; native lazy loading where supported.
        libraryDemand.delete(frame);img.loading='lazy';img.src=url;return;
      }
      if(!libraryCoverObserver)libraryCoverObserver=new global.IntersectionObserver(entries=>{
        for(const entry of entries){
          const next=libraryDemand.get(entry.target);if(!next)continue;
          next.visible=entry.isIntersecting;
          if(!next.visible||next.queued)continue;
          next.queued=true;
          if(!libraryArtworkController)libraryArtworkController=musicArtworkController();
          const valid=()=>!disposed&&root.contains(next.frame)&&libraryDemand.get(next.frame)===next&&next.visible;
          void libraryArtworkController.then(controller=>
            controller&&controller===global.navigator?.serviceWorker?.controller
              ?next.start():readCatalog(backendId,valid,next.start,artworkReads)
          ).finally(()=>{next.queued=false;});
        }
      },{rootMargin:'0px'});
      libraryCoverObserver.observe(frame);
    }
    function previewAlbum(id){
      if(features.artwork!==true||!id||id===lastAlbumArtwork)return;
      lastAlbumArtwork=id;albumCover.hidden=true;albumPlaceholder.hidden=false;
      requestLibraryArtwork(albumArt,albumCover,id);
    }

    const clock=ms=>Number.isFinite(ms)&&ms>=0?Math.floor(ms/60000)+':'+String(Math.floor(ms/1000)%60).padStart(2,'0'):'—';
    controls.hidden=features.nativeControl!==true;
    button(controls,word('Vorheriger Titel','Previous'),()=>command('controlMusic',{action:'previous'}));
    button(controls,'−10 s',()=>command('controlMusic',{action:'seekRelative',seconds:-10}));
    const pause=button(controls,word('Wiedergabe','Play'),()=>command('controlMusic',{action:playback&&playback.mode==='playing'?'pause':'play'}));
    button(controls,'Stop',()=>command('controlMusic',{action:'stop'},true));
    button(controls,'+10 s',()=>command('controlMusic',{action:'seekRelative',seconds:10}));
    button(controls,word('Nächster Titel','Next'),()=>command('controlMusic',{action:'next'}));
    button(viewControls,'Player',()=>open('player',{},word('Wiedergabe','Playback')));
    if(features.lyrics===true)button(viewControls,word('Songtexte','Lyrics'),()=>open('lyrics',{},word('Songtexte · TV','Lyrics · TV')));
    if(features.artwork===true)button(viewControls,'Cover',()=>open('cover',{},'Cover'));
    if(features.catalog===true){
      button(viewControls,word('Musik','Music'),()=>backToLibrary());
      const close=button(player,'×',()=>backToLibrary());close.className='suite-music-close';close.setAttribute('aria-label',word('TV-Player schließen','Close TV player'));close.title=word('TV-Player schließen','Close TV player');
    }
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
      if(disposed||mutationBusy)return false;mutationBusy=true;
      const feedback=method==='editMusic'?editStatus:commandStatus;
      try{
        await api[method]({...opts(),headers:options.mutationHeaders?options.mutationHeaders():{}},body);
        if(disposed)return false;
        feedback.textContent=method==='editMusic'?word('Änderung bestätigt','Edit confirmed'):word('Auftrag angenommen – Status wird gelesen','Request accepted – reading state');
        if(returnLibrary&&!libraryRoute(route.kind))backToLibrary();
        if(method==='editMusic'&&artistPreviewEnabled())invalidateArtistTracks();
        refresh(true,true);return true;
      }catch(e){if(!disposed){feedback.textContent=word('Aktion nicht bestätigt: ','Action not confirmed: ')+errorText(e);refresh(true,method==='editMusic');}return false;}
      finally{mutationBusy=false;}
    }
    function closePlaylistEdit(restoreFocus=false){
      const previous=playlistEdit;playlistEdit=null;++playlistEditEpoch;playlistEditor.hidden=true;
      playlistChoices.replaceChildren();playlistChoiceStatus.textContent='';playlistName.value='';
      if(restoreFocus&&previous&&previous.trigger&&root.contains(previous.trigger))previous.trigger.focus();
    }
    function beginPlaylistEdit(action,fields,item=null,trigger=null){
      closePlaylistEdit();editStatus.textContent='';
      playlistEdit={action,fields,trigger};playlistEditor.hidden=false;
      playlistHeading.textContent=action==='appendTrack'?word('Zu Playlist hinzufügen: ','Add to playlist: ')+item.title:
        action==='renamePlaylist'?word('Playlist umbenennen','Rename playlist'):word('Neue Playlist','New playlist');
      playlistName.value=action==='renamePlaylist'?item.title:'';
      playlistName.focus();
      if(action==='appendTrack')void readPlaylistChoices(0);
    }
    async function readPlaylistChoices(offset){
      const edit=playlistEdit,epoch=++playlistEditEpoch;
      if(!edit||edit.action!=='appendTrack')return;
      playlistChoiceStatus.textContent=word('Playlists werden geladen …','Loading playlists …');
      const current=()=>!disposed&&playlistEdit===edit&&epoch===playlistEditEpoch;
      try{
        const data=await readCatalog(backendId,current,()=>api.getMusicCatalog('playlists',opts({offset,limit:12})));
        if(!current()||!data)return;
        playlistChoices.replaceChildren();
        for(const item of data.items||[])if(item.playlistId&&item.title&&!item.truncated){
          button(playlistChoices,item.title,()=>{playlistName.value=item.title;playlistName.focus();});
        }
        if(offset>0)button(playlistChoices,word('Vorherige Playlists','Previous playlists'),()=>readPlaylistChoices(Math.max(0,offset-12)));
        if(data.more)button(playlistChoices,word('Weitere Playlists','More playlists'),()=>readPlaylistChoices(offset+12));
        playlistChoiceStatus.textContent=(data.items||[]).length?'':word('Keine Playlists auf dieser Seite','No playlists on this page');
      }catch(e){if(current()&&!revoked(e))playlistChoiceStatus.textContent=word('Playlists konnten nicht geladen werden: ','Unable to load playlists: ')+errorText(e);}
    }
    function navigate(next){
      closePlaylistEdit();editStatus.textContent='';clearMore();resetAlbumPreview();
      route=next;++revision;page=null;paintedPage='';clearLibraryArtwork();rows.replaceChildren();pages.replaceChildren();heading.textContent=route.label;
      root.dataset.musicView=route.kind;player.hidden=features.catalog===true&&libraryRoute(route.kind);
      lastAlbumArtwork='';resetAlbumArtwork();
      paintRoute();paintGenreTabs();
      playlistTools.hidden=features.catalogEdit!==true||route.kind!=='playlists';
      status.textContent=word('Wird geladen …','Loading …');refresh(false,true);
    }
    function open(kind,query,label,push=true,genreContext='',albumItem=null,artistItem=null){
      if(push)history.push(route);navigate({kind,query:query||{},label,offset:0,genreContext,albumItem,artistItem});
    }
    function openArtist(item){
      const genre=features.groupGenre===true?route.genreContext:'';
      open('albums',{artist:item.title,...(genre?{genre}:{})},word('Diskografie','Discography'),true,genre||'',null,item);
    }
    function paintRoute(){
      heading.className=route.kind==='lyrics'?'suite-music-lyrics-heading':'';
      albumSortBox.hidden=!albumOverview();albumSort.value=route.albumSort||'albumAsc';
      rows.dataset.albumPresentation=albumOverview()?albumPresentation:'grid';
      root.dataset.artistSplit=String(artistSplit());artistSidebar.hidden=!artistSplit();
      root.dataset.artistTracks=String(artistPreviewEnabled());
      trackColumns.hidden=!(route.kind==='tracks'&&!route.query.albumId);
      if(artistSplit()){
        const scope=route.genreContext||'';
        if(artistScope!==scope){artistList.replaceChildren();artistFilter.value='';artistScope=scope;}
        for(const row of artistList.children){const selected=route.artistItem&&row.dataset.artistName===route.artistItem.title;
          row.children[0].setAttribute('aria-current',String(!!selected));}
      }
      const album=route.kind==='tracks'&&!!route.query.albumId;
      const artist=route.kind==='albums'&&route.artistItem;
      albumHeader.hidden=!album;albumTrackHeading.hidden=!album;heading.hidden=album;artistHeader.hidden=!artist;
      if(artist){
        artistTitle.textContent=artist.title;
        artistAvatar.textContent=artistInitials(artist.title);
        artistMeta.textContent=[route.genreContext,Number.isFinite(artist.trackCount)?artist.trackCount+' '+word('Titel','tracks'):''].filter(Boolean).join(' · ');
        artistAlbumCount.textContent='';
      }
      for(const [kind,tab] of navigation){
        const selected=kind==='favorites'?route.kind==='tracks'&&!!route.query.favorites:
          artist?kind==='artists':album?kind==='albums':kind===route.kind&&!route.query.favorites;
        if(selected)tab.setAttribute('aria-current','page');else tab.removeAttribute('aria-current');
      }
      albumActions.replaceChildren();
      if(album){
        const item=route.albumItem||{albumId:route.query.albumId,title:route.label};
        albumTitle.textContent=item.title||route.label;
        albumMeta.textContent=[item.albumArtist||item.artist,Number.isFinite(item.trackCount)?item.trackCount+' '+word('Titel','tracks'):''].filter(Boolean).join(' · ');
        playbackActions(albumActions,'albums',item);
        if(item.artworkTrackId)previewAlbum(item.artworkTrackId);
      }
    }
    const genreKinds=[['albums',word('Alben','Albums')],['artists',word('Interpreten','Artists')],['tracks',word('Titel','Tracks')]];
    function openGenre(genre,kind=features.groupGenre===true?'albums':'tracks',artist=''){
      const name=(genreKinds.find(entry=>entry[0]===kind)||genreKinds[2])[1];
      open(kind,{genre,...(artist?{artist}:{})},genre+' · '+name,true,genre);
    }
    function paintGenreTabs(){
      genreTabs.replaceChildren();
      genreTabs.hidden=features.groupGenre!==true||!route.genreContext;
      if(genreTabs.hidden)return;
      for(const [kind,name] of genreKinds){
        const tab=button(genreTabs,name,()=>openGenre(route.genreContext,kind));
        tab.setAttribute('aria-pressed',String(route.kind===kind&&!route.query.albumId&&!route.query.artist));
      }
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
        navigation.push([kind,button(nav,word(de,english),()=>open(kind,{},word(de,english)))]);
    if(features.catalog===true&&features.nativeControl===true)navigation.push(['player',button(nav,word('TV-Player','TV player'),()=>open('player',{},word('Wiedergabe','Playback')))]);
    search.hidden=features.catalog!==true;
    if(features.catalog===true)navigation.push(['favorites',button(nav,word('Favoriten','Favorites'),()=>open('tracks',{favorites:true},word('Favoriten','Favorites')))]);
    button(nav,word('Zurück','Back'),()=>{if(history.length)navigate(history.pop());});
    search.addEventListener('submit',e=>{e.preventDefault();const q=input.value.trim();open('tracks',q?{search:q}:{},word('Suche','Search'));});
    function play(kind,id,enqueue=false){
      if(id&&features.catalogPlay===true&&(kind!=='album'||features.albumPlay===true))command('playMusic',{kind,[kind==='album'?'albumId':kind==='playlist'?'playlistId':'trackId']:id,enqueue});
    }
    const label=item=>[item.title,item.artist||item.albumArtist,item.trackCount===undefined?'':item.trackCount+' '+word('Titel','tracks')].filter(Boolean).join(' · ');
    function playbackActions(parent,kind,item){
      const id=kind==='albums'?item.albumId:kind==='playlists'?item.playlistId:kind==='tracks'?item.trackId:null;
      if(!id)return;
      const local=browserEnabled&&(kind!=='albums'||features.albumIdentity===true);
      const native=features.catalogPlay===true&&(kind!=='albums'||features.albumPlay===true);
      if(local){
        const here=button(parent,word('▶ Hier','▶ Here'),()=>playBrowser(kind,item,false));
        here.className='suite-music-play-here';here.setAttribute('aria-label',word('Hier abspielen: ','Play here: ')+item.title);
      }
      if(native){
        const tv=button(parent,word('TV','TV'),()=>play(kind==='albums'?'album':kind==='playlists'?'playlist':'track',id));
        tv.setAttribute('aria-label',word('Am TV abspielen: ','Play on TV: ')+item.title);
      }
    }
    function paintPage(data,appendPage=false){
      const signature=JSON.stringify([revision,data]);
      if(route.kind!=='lyrics'&&signature===paintedPage){status.textContent=(data.items||[]).length?'':word('Keine Einträge','No entries');return;}
      paintedPage=signature;
      // Retire only old list demand; the album header persists across its track pages.
      if(!appendPage)for(const [frame] of libraryDemand)if(rows.contains(frame)){
        libraryDemand.delete(frame);if(libraryCoverObserver)libraryCoverObserver.unobserve(frame);
      }
      const albumTracks=route.kind==='tracks'&&!!route.query.albumId;
      const tableTracks=route.kind==='tracks'&&!albumTracks;
      if(artistPreviewEnabled())previewCards.clear();
      rows.dataset.layout=albumTracks?'album-tracks':route.kind==='albums'?'albums':route.kind==='artists'?'artists':route.kind==='genres'?'genres':route.kind==='playlists'?'playlists':'list';
      if(route.kind==='tracks'&&route.query.albumId){
        const first=(data.items||[])[0];
        if(!lastAlbumArtwork&&first)previewAlbum(first.trackId);
        if(!albumMeta.textContent&&first)albumMeta.textContent=first.albumArtist||first.artist||'';
      }
      const active=doc.activeElement,key=active&&rows.contains(active)?active.dataset.musicKey:null,next=[];
      if(route.kind==='lyrics'){
        const lines=data.lines||[],anchor=playback&&playback.positionAnchorMs;
        let selected=-1;
        if(Number.isFinite(anchor))for(let i=0;i<lines.length;i++)if(Number.isFinite(lines[i].timeMs)&&lines[i].timeMs<=anchor)selected=i;
        for(const [index,line] of lines.entries()){
          const lyric=node('p',line.timeMs===null?line.text:clock(line.timeMs)+'  '+line.text,'suite-music-lyric-line');
          if(index===selected){lyric.setAttribute('aria-current','true');lyric.style&&(lyric.style.fontWeight='bold');}
          next.push(lyric);
        }
        status.textContent=data.state==='pending'?word('Songtext wird geladen …','Loading lyrics …'):data.state==='notCurrent'?word('Titel gewechselt','Track changed'):next.length?'':word('Kein Songtext','No lyrics');
      }else{
        for(const [index,item] of (data.items||[]).entries()){
          const kind=route.kind,row=node('div',undefined,kind==='albums'?'suite-music-album-card':kind==='artists'?'suite-music-artist-card':kind==='genres'?'suite-music-genre-card':kind==='playlists'?'suite-music-playlist-card':'suite-music-row');
          if(kind==='tracks')row.dataset.layout='track';
          if(albumTracks)row.dataset.albumTrack='true';
          if(tableTracks)row.dataset.tableTrack='true';
          row.dataset.musicItem=kind;
          const primary=button(row,label(item),()=>{
            if(kind==='albums'&&item.albumId&&features.albumIdentity===true){
              if(artistPreviewEnabled())selectArtistAlbum(item,true);
              else open('tracks',{albumId:item.albumId},item.title,true,route.genreContext,item);
            }
            else if(kind==='artists'&&features.filteredAlbums===true)openArtist(item);
            else if(kind==='genres')openGenre(item.title);
            else if(kind==='playlists'&&item.playlistId)open('tracks',{playlistId:item.playlistId},item.title);
            else if(kind==='tracks'){if(features.catalogPlay===true)play('track',item.trackId);else if(browserEnabled)playBrowser(kind,item,false);}
          });
          primary.dataset.musicKey=JSON.stringify([kind,item.albumId||item.playlistId||item.trackId||item.title,item.position||index]);
          if(kind==='albums'&&artistPreviewEnabled()&&item.albumId){
            previewCards.set(item.albumId,{row,primary,item});
            row.addEventListener('mouseenter',()=>selectArtistAlbum(item,false,true));
            primary.addEventListener('mouseenter',()=>selectArtistAlbum(item,false,true));
            primary.addEventListener('focus',()=>selectArtistAlbum(item,false,true));
          }
          if(kind==='queue'){primary.textContent=(item.position===data.selected?'▶ ':'')+item.position+'. '+label(item);primary.disabled=true;}
          if(kind==='playlists'){
            primary.setAttribute('aria-label',label(item));primary.title=label(item);primary.textContent='';
            const icon=node('span','♫','suite-music-playlist-icon');icon.setAttribute('aria-hidden','true');
            const info=node('span',undefined,'suite-music-track-main');info.appendChild(node('span',item.title,'suite-music-item-title'));
            if(Number.isFinite(item.trackCount))info.appendChild(node('small',item.trackCount+' '+word('Titel','tracks'),'suite-music-item-subtitle'));
            primary.append(icon,info);
          }
          if(kind==='genres'){
            primary.setAttribute('aria-label',label(item));primary.textContent='';
            const image=node('img',undefined,'suite-music-genre-image');image.alt='';image.src=genrePicture(item.title);
            const caption=node('span',undefined,'suite-music-genre-caption');caption.append(node('strong',item.title),node('small',Number.isFinite(item.trackCount)?item.trackCount+' '+word('Titel','tracks'):''));
            primary.append(image,caption);
          }
          if(kind==='artists'){
            row.dataset.artistName=item.title;
            primary.setAttribute('aria-label',label(item));primary.title=label(item);primary.textContent='';
            const avatar=node('span',artistInitials(item.title),'suite-music-artist-avatar');
            avatar.setAttribute('aria-hidden','true');
            const info=node('span',item.title,'suite-music-item-title');
            const count=node('span',Number.isFinite(item.trackCount)?String(item.trackCount):'','suite-music-artist-count');
            if(Number.isFinite(item.trackCount))count.title=item.trackCount+' '+word('Titel','tracks');
            primary.append(avatar,info,count);
          }
          if(kind==='albums'||kind==='tracks'){
            primary.setAttribute('aria-label',label(item));primary.title=label(item);primary.textContent='';
            if(kind==='albums'){
              const frame=node('span',undefined,'suite-music-art-frame'),placeholder=node('span','♫','suite-music-art-placeholder');
              placeholder.setAttribute('aria-hidden','true');frame.appendChild(placeholder);
              if(features.artwork===true&&item.artworkTrackId){
                const img=node('img',undefined,'suite-music-cover suite-music-card-cover');img.alt='';img.hidden=true;
                img.addEventListener('load',()=>{img.hidden=false;placeholder.hidden=true;});
                img.addEventListener('error',()=>{img.hidden=true;placeholder.hidden=false;});
                frame.appendChild(img);requestLibraryArtwork(frame,img,item.artworkTrackId);
              }
              primary.appendChild(frame);
            }
            if(albumTracks){
              // Native tags describe the release; preserve native result order.
              const tagged=Number.isInteger(item.number)&&item.number>0;
              const disc=Number.isInteger(item.disc)&&item.disc>0?item.disc:null;
              const position=node('span',String(tagged?item.number:route.offset+index+1),'suite-music-track-position');
              position.title=tagged?word('Tracknummer','Track number'):word('Position in der Liste','List position');
              if(disc)position.title=word('Disc','Disc')+' '+disc+' · '+position.title;
              const main=node('span',undefined,'suite-music-track-main');
              main.appendChild(node('span',item.title,'suite-music-item-title'));
              const metadata=[item.artist||item.albumArtist,disc?'Disc '+disc:'',Number.isInteger(item.year)&&item.year>0?String(item.year):''].filter(Boolean).join(' · ');
              if(metadata)main.appendChild(node('small',metadata,'suite-music-item-subtitle'));
              const duration=node('span',clock(item.durationMs),'suite-music-track-duration');
              primary.append(position,main,duration);
            }else if(tableTracks){
              for(const [col,value] of [['number',String(route.offset+index+1)],['title',item.title],['artist',item.artist||item.albumArtist||'—'],['album',item.album||'—'],['year',Number.isInteger(item.year)&&item.year>0?String(item.year):'—'],['duration',clock(item.durationMs)]]){
                const cell=node('span',value,'suite-music-table-cell');cell.dataset.col=col;cell.title=value;primary.appendChild(cell);
              }
            }else{
              primary.appendChild(node('span',item.title,'suite-music-item-title'));
              const subtitle=[kind==='albums'&&route.artistItem?'':item.artist||item.albumArtist,kind==='tracks'?item.album:'',kind==='tracks'&&Number.isInteger(item.year)&&item.year>0?String(item.year):'',kind==='tracks'&&Number.isFinite(item.durationMs)?clock(item.durationMs):'',kind==='albums'&&Number.isFinite(item.trackCount)?item.trackCount+' '+word('Titel','tracks'):''].filter(Boolean).join(' · ');
              if(subtitle)primary.appendChild(node('small',subtitle,'suite-music-item-subtitle'));
            }
          }
          const actions=node('details',undefined,'suite-music-row-actions'),summary=node('summary','⋯');
          summary.setAttribute('aria-label',word('Weitere Aktionen','More actions')+': '+item.title);actions.appendChild(summary);
          const id=kind==='albums'?item.albumId:kind==='playlists'?item.playlistId:kind==='tracks'?item.trackId:null,playKind=kind==='albums'?'album':kind==='playlists'?'playlist':'track';
          if(id&&features.catalogPlay===true&&(kind!=='albums'||features.albumPlay===true)){button(actions,word('Am TV abspielen','Play on TV'),()=>play(playKind,id)).setAttribute('aria-label',word('Abspielen','Play')+' '+item.title);
            button(actions,word('Am TV einreihen','Queue on TV'),()=>play(playKind,id,true)).setAttribute('aria-label',word('Zur Warteschlange','Enqueue')+' '+item.title);}
          if(browserEnabled&&id&&
             (kind!=='albums'||features.albumIdentity===true)){
            button(actions,word('Hier abspielen','Play here'),()=>playBrowser(kind,item,false));
            button(actions,word('Hier einreihen','Queue here'),()=>playBrowser(kind,item,true));
          }
          if(features.catalogEdit===true&&kind==='tracks'&&item.trackId){
            const append=button(actions,word('Zu Playlist hinzufügen','Add to playlist'),()=>beginPlaylistEdit('appendTrack',{trackId:item.trackId},item,append));
            if(route.query.playlistId){
              const fields={playlistId:route.query.playlistId,trackId:item.trackId};
              button(actions,word('Nach oben','Move up'),()=>command('editMusic',{action:'moveUp',...fields}));
              button(actions,word('Nach unten','Move down'),()=>command('editMusic',{action:'moveDown',...fields}));
              button(actions,word('Entfernen','Remove'),()=>command('editMusic',{action:'removeTrack',...fields}));
            }
          }
          if(features.catalogEdit===true&&kind==='playlists'&&item.playlistId){
            const rename=button(actions,word('Umbenennen','Rename'),()=>beginPlaylistEdit('renamePlaylist',{playlistId:item.playlistId},item,rename));
            button(actions,word('Löschen','Delete'),()=>{if(global.confirm(word('Playlist löschen?','Delete playlist?')+' '+item.title))command('editMusic',{action:'deletePlaylist',playlistId:item.playlistId});});
          }
          const quick=node('div',undefined,'suite-music-item-actions');
          playbackActions(quick,kind,item);
          if(features.catalogEdit===true&&kind==='tracks'&&item.trackId){
            const favorite=button(quick,item.favorite?'♥':'♡',()=>command('editMusic',{action:'setFavorite',trackId:item.trackId,favorite:!item.favorite}));
            favorite.className='suite-music-favorite';favorite.setAttribute('aria-pressed',String(!!item.favorite));
            favorite.setAttribute('aria-label',word('Favorit umschalten','Toggle favorite'));favorite.title=word('Favorit umschalten','Toggle favorite');
          }
          if(quick.children.length)row.appendChild(quick);
          if(actions.children.length>1)row.appendChild(actions);
          next.push(row);
        }
        status.textContent=next.length?'':word('Keine Einträge','No entries');
      }
      if(route.kind==='artists'){
        artistList.replaceChildren(...next);artistListTitle.textContent=word('Interpreten','Artists')+' ('+next.length+')';filterArtists();
        rows.replaceChildren();heading.textContent=word('Interpret auswählen','Choose an artist');
      }else if(appendPage)rows.append(...next);else rows.replaceChildren(...next);
      // Album covers belong to their cards; no focus-triggered extra preview.
      if(key)for(const row of next)for(const child of row.children||[])if(child.dataset.musicKey===key)child.focus();
      pages.replaceChildren();
      if(wholeMetadata(route)){
        if(route.kind==='albums'&&route.artistItem){
          artistAlbumCount.textContent=next.length+' '+(next.length===1?word('Album','album'):word('Alben','albums'));
          if(artistPreviewEnabled()){
            if(pinnedAlbum&&!previewCards.has(pinnedAlbum))pinnedAlbum=null;
            const selected=previewCards.get(pinnedAlbum||previewAlbumItem?.albumId)||previewCards.values().next().value;
            if(selected){selectArtistAlbum(selected.item);syncAlbumPreview();}
            else{resetAlbumPreview();artistTrackTitle.textContent=word('Keine Alben verfügbar','No albums available');}
          }
        }
        return;
      }
      if(continuous()){
        browseCount=appendPage?browseCount+next.length:next.length;
        showMore(data);return;
      }
      if(route.offset>0)button(pages,word('Vorherige Seite','Previous page'),()=>changePage(-12));
      if(route.offset>0||data.more)pages.appendChild(node('span',word('Seite ','Page ')+(Math.floor(route.offset/12)+1),'suite-music-page-label'));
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
              if(old&&route.kind==='lyrics'&&old.trackId!==playback.trackId){
                route={...route,offset:0};++revision;page=null;paintedPage='';rows.replaceChildren();pages.replaceChildren();
              }else if(old&&route.offset&&route.kind==='queue'&&old.queueRevision!==playback.queueRevision){route={...route,offset:0};++revision;}
              if(old&&old.libraryRevision!==playback.libraryRevision&&(continuous()||wholeMetadata(route))){
                if(artistPreviewEnabled()){previewCache.clear();cancelAlbumPreview();}
                clearMore();route={...route,offset:0};++revision;page=null;paintedPage='';clearLibraryArtwork();rows.replaceChildren();
              }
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
              const current=()=>!disposed&&version===revision;
              const appendPage=browseMore&&continuous();
              let data;
              if(wholeMetadata(request))data=await readWholeMetadata(request,current);
              else if(albumOverview()&&request.albumSort&&request.albumSort!=='albumAsc'){
                if(!sortResult){sortResult=await readSortedAlbums(request,current);if(!current()||!sortResult)continue;}
                data={items:sortResult.slice(request.offset,request.offset+100),more:request.offset+100<sortResult.length};
              }else data=await readCatalog(backendId,current,()=>api.getMusicCatalog(request.kind,opts(q)));
              if(disposed)return;if(version!==revision||!data)continue;
              browseMore=false;
              if(page&&request.offset&&((request.kind==='queue'&&page.queueRevision!==data.queueRevision)||(request.kind==='lyrics'&&page.revision!==data.revision))){route={...route,offset:0};++revision;pendingPage=true;continue;}
              // Refreshing a previously appended last page with unchanged data
              // keeps the existing cards; on changed data restart from zero.
              if(continuous()&&!appendPage&&request.offset>0&&JSON.stringify(page)!==JSON.stringify(data)){
                clearMore();route={...route,offset:0};++revision;page=null;paintedPage='';pendingPage=true;continue;
              }
              if(continuous()&&!appendPage&&request.offset>0&&JSON.stringify(page)===JSON.stringify(data)){pageStale=false;status.textContent='';continue;}
              page=data;pageStale=false;heading.textContent=route.label;paintPage(data,appendPage);
            }catch(e){if(disposed)return;if(version!==revision)continue;if(revoked(e))return;if(browseMore){route={...route,offset:Math.max(0,route.offset-(sortResult?100:12))};browseMore=false;loadMore.disabled=false;loadMore.hidden=false;}pageStale=true;status.textContent=word('Abruf fehlgeschlagen – bisherige Daten bleiben erhalten: ','Read failed – previous data retained: ')+errorText(e);}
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
    heading.textContent=route.label;root.dataset.musicView=route.kind;player.hidden=features.catalog===true&&libraryRoute(route.kind);paintRoute();refresh();
    function openHome(kind,item,action){
      if(disposed||features.catalog!==true)return;
      if(kind==='library'){open('albums',{},word('Alben','Albums'));return;}
      if(kind==='genres')openGenre(item.title);
      else if(kind==='playlists')open('tracks',{playlistId:item.playlistId},item.title);
      else if(kind==='favorites')open('tracks',{favorites:true},word('Favoriten','Favorites'));
      else if(kind==='albums'&&item.albumId)open('tracks',{albumId:item.albumId},item.title,true,'',item);
      else if(kind==='tracks')open('tracks',item.albumId?{albumId:item.albumId}:{},item.album||word('Titel','Tracks'));
      const track=kind==='favorites'||kind==='tracks';
      if(action==='local')playBrowser(track?'tracks':kind,item,false);
      else if(action==='native')play(track?'track':kind==='playlists'?'playlist':'album',track?item.trackId:kind==='playlists'?item.playlistId:item.albumId);
    }
    return {openHome,dispose(){if(disposed)return;disposed=true;resetAlbumPreview();clearMore();clearLibraryArtwork();if(source)source.close();if(ownsBrowser)browserOwner.dispose();if(root.parentNode===host)root.remove();}};
  }
  // Optional Home view, backed only by bounded native catalog pages. Never
  // fetch the complete library or create a playback owner in a rail.
  function musicArtworkController(){
    const controller=global.navigator?.serviceWorker?.controller;
    if(!controller||typeof global.MessageChannel!=='function'||typeof global.setTimeout!=='function')
      return Promise.resolve(null);
    return new Promise(resolve=>{
      const channel=new global.MessageChannel();
      let timer=null,settled=false;
      function finish(value){
        if(settled)return;settled=true;
        if(timer!==null)global.clearTimeout(timer);
        channel.port1.close();resolve(value);
      }
      channel.port1.onmessage=event=>finish(event.data?.schema===1&&event.data.nativeNetworkSerialized===true?controller:null);
      timer=global.setTimeout(()=>finish(null),150);
      try{controller.postMessage({type:'vdr-suite-music-artwork-lane'},[channel.port2]);}
      catch(_){finish(null);}
    });
  }
  function mountHome(host,options){
    const doc=host.ownerDocument,api=options.api,features=options.providerFeatures||{};
    const en=String(options.locale||'').startsWith('en'),word=(de,english)=>en?english:de;
    let disposed=false,source=null,busy=false,pending=false,force=false,revision=null,historyPending=false;
    let observer=null,coverObserver=null,near=typeof global.IntersectionObserver!=='function';
    const coverDemand=new Map(),coverGroups=new Map();
    const parallelArtwork=musicArtworkController();
    function visibleDemand(target,demand){
      return !disposed&&demand.visible&&target.isConnected!==false&&coverDemand.get(target)===demand;
    }
    function enqueueCover(url){
      if(disposed||coverGroups.has(url))return;
      const matching=()=>Array.from(coverDemand).filter(([target,demand])=>
        demand.url===url&&visibleDemand(target,demand));
      if(!matching().length)return;
      const group={};coverGroups.set(url,group);
      const start=()=>{
        const visible=matching();
        for(const [target] of visible){coverDemand.delete(target);coverObserver.unobserve(target);}
        return Promise.all(visible.map(([,demand])=>demand.start()));
      };
      // The worker can satisfy cached images independently, even while a
      // cold cover is waiting on MP3. Only network misses are serialized.
      void parallelArtwork.then(controller=>
        controller&&controller===global.navigator?.serviceWorker?.controller
          ? start() : readCatalog(options.backendId,()=>matching().length>0,start,artworkReads)
      ).finally(()=>{
        if(coverGroups.get(url)===group)coverGroups.delete(url);
        enqueueCover(url);
      });
    }
    function requestCover(card,img,url,fallbackUrl){
      const fallback=()=>{
        if(fallbackUrl&&fallbackUrl!==url&&!disposed&&host.contains(card))
          requestCover(card,img,fallbackUrl);
      };
      if(typeof global.IntersectionObserver!=='function'){
        img.addEventListener('error',fallback,{once:true});img.src=url;return;
      }
      if(!coverObserver)coverObserver=new global.IntersectionObserver(entries=>{
        for(const entry of entries){
          const demand=coverDemand.get(entry.target);if(!demand)continue;
          demand.visible=entry.isIntersecting;
          if(demand.visible)enqueueCover(demand.url);
        }
      },{rootMargin:'0px'});
      coverDemand.set(card,{visible:false,url,start(){
        return new Promise(resolve=>{
          img.addEventListener('load',resolve,{once:true});
          img.addEventListener('error',()=>{resolve();fallback();},{once:true});
          img.loading='eager';img.src=url;
        });
      }});
      coverObserver.observe(card);
    }
    const historyEnabled=features.recentlyListened===true&&typeof api.getMusicHistory==='function';
    const sampleState=options.sampleState||{items:null,revision:null};
    const sections=new Map(),opts=query=>({backendId:options.backendId,cache:'no-store',...(query?{query}:{})});
    // Existing backend-scoped Home state survives module navigation only.
    const cachedRails=sampleState.rails||(sampleState.rails=new Map());
    revision=sampleState.catalogRevision??null;
    const painted=new Map();
    let connected=false;
    function node(tag,text,cls){const e=doc.createElement(tag);if(text!==undefined)e.textContent=text;if(cls)e.className=cls;return e;}
    function button(parent,text,action){
      const b=node('button',text);b.type='button';b.addEventListener('click',()=>{if(!disposed)action();});parent.appendChild(b);return b;
    }
    const definitions=[
      ['albums','albums',{sample:true},word('Musik entdecken','Discover music')],
      ['genres','genres',{},word('Musik nach Genre','Music by genre')],
      ['favorites','tracks',{favorites:true},word('Meine Favoriten','My favorites')],
      ['playlists','playlists',{},word('Meine Playlists','My playlists')],
      ['history',null,{},word('Zuletzt gehört (lokal)','Recently listened (local)')]
    ];
    const root=node('div',undefined,'suite-music-home');
    const loadStatus=node('p',word('Musik wird bei Sichtbarkeit geladen …','Music loads when visible …'),'suite-music-home-status');
    loadStatus.setAttribute('role','status');
    root.appendChild(loadStatus);
    host.replaceChildren(root);host.hidden=true;
    function paint(kind,title,items){
      const signature=JSON.stringify(items);
      if(painted.get(kind)===signature)return;
      painted.set(kind,signature);
      let section=sections.get(kind);
      if(section&&coverObserver)for(const card of coverDemand.keys()){
        if(section.contains(card)){coverDemand.delete(card);coverObserver.unobserve(card);}
      }
      if(!section){
        section=node('section');sections.set(kind,section);
        // Insert only this new rail. Replacing all root children would
        // detach already mounted rails and their in-flight image elements.
        const position=definitions.findIndex(d=>d[0]===kind);
        const following=definitions.slice(position+1).map(d=>sections.get(d[0])).find(Boolean);
        root.insertBefore(section,following||loadStatus);
      }
      const heading=node('div',undefined,'media-home-section-heading');
      heading.appendChild(node('h3',title));
      const rail=node('div',undefined,'media-home-discovery-rail');
      if(kind==='albums'){
        const shortcut=button(rail,undefined,()=>options.open('library',null,'browse'));
        shortcut.className='media-home-discovery-card suite-music-library-shortcut';
        const symbol=node('span','♫','suite-music-home-icon');symbol.setAttribute('aria-hidden','true');
        shortcut.append(symbol,node('span',word('Musikbibliothek','Music library')));
      }
      // History represents releases visually, but each track retains its
      // exact playback identity and its original artwork as a fallback.
      // Never group by a display title or artist: only native albumId.
      const historyCovers=new Map();
      if(kind==='history'){
        const candidates=new Map();
        for(const item of items){
          if(!item||!item.albumId)continue;
          const id=item.historyKind==='album'?item.artworkTrackId:item.trackId;
          if(!id)continue;
          if(!candidates.has(item.albumId))candidates.set(item.albumId,[]);
          candidates.get(item.albumId).push(id);
        }
        const previous=sampleState.historyCovers||new Map();
        for(const [albumId,ids] of candidates){
          const known=(sampleState.items||[]).find(item=>item&&item.albumId===albumId&&item.artworkTrackId);
          const prior=previous.get(albumId);
          historyCovers.set(albumId,known?known.artworkTrackId:ids.includes(prior)?prior:ids[0]);
        }
        sampleState.historyCovers=historyCovers;
      }
      for(const item of items){
        if(!item||!item.title||(kind==='albums'&&!item.albumId)||(kind==='favorites'&&!item.trackId)||(kind==='playlists'&&!item.playlistId))continue;
        const itemKind=kind==='history'?(item.historyKind==='album'?'albums':'tracks'):kind;
        const card=node('div',undefined,'suite-music-home-card');
        const b=button(card,undefined,()=>options.open(itemKind,item,kind==='history'&&itemKind==='tracks'&&features.independentAudio===true?'local':'browse'));
        b.className='media-home-discovery-card';
        const id=itemKind==='favorites'||itemKind==='tracks'?item.trackId:item.artworkTrackId;
        if(kind==='genres'){
          b.className+=' suite-music-genre-card';
          const hue=Array.from(item.title).reduce((n,c)=>(n*31+c.codePointAt(0))%360,0);
          b.style.background='linear-gradient(145deg,hsl('+hue+' 36% 30%),hsl('+hue+' 30% 16%))';
          const symbol=node('span','♫','suite-music-home-icon');symbol.setAttribute('aria-hidden','true');b.appendChild(symbol);
        }else if(!id||features.artwork!==true){
          const symbol=node('span','♫','suite-music-home-icon');symbol.setAttribute('aria-hidden','true');b.appendChild(symbol);
        }
        if(features.artwork===true&&id){
          const img=node('img');img.alt='';img.loading='lazy';img.decoding='async';img.fetchPriority='low';
          img.style.aspectRatio='1';img.style.objectFit='cover';img.hidden=true;
          const placeholder=node('span','♫','suite-music-home-icon');placeholder.setAttribute('aria-hidden','true');
          img.addEventListener('load',()=>{img.hidden=false;placeholder.hidden=true;});
          img.addEventListener('error',()=>{img.hidden=true;placeholder.hidden=false;});b.append(img,placeholder);
          const coverId=historyCovers.get(item.albumId)||id;
          requestCover(b,img,api.musicArtworkUrl(opts({trackId:coverId})),
            coverId===id?null:api.musicArtworkUrl(opts({trackId:id})));
        }
        b.appendChild(node('span',item.title));
        const subtitle=[kind==='history'?(itemKind==='albums'?word('Album','Album'):word('Titel','Track')):'',item.artist||item.albumArtist,kind==='history'&&itemKind==='tracks'?item.album:'',Number.isFinite(item.trackCount)?item.trackCount+' '+word('Titel','tracks'):''].filter(Boolean).join(' · ');
        if(subtitle)b.appendChild(node('small',subtitle));
        if(kind!=='genres'){
          const actions=node('div',undefined,'suite-music-home-actions');
          const native=features.catalogPlay===true&&(itemKind!=='albums'||features.albumPlay===true);
          const local=features.independentAudio===true;
          if(native&&local){
            const targets=node('div',undefined,'suite-music-home-targets');targets.hidden=true;
            const toggle=button(actions,word('▶ Abspielen','▶ Play'),()=>{
              targets.hidden=!targets.hidden;toggle.setAttribute('aria-expanded',String(!targets.hidden));
            });
            toggle.setAttribute('aria-expanded','false');
            const choose=(label,mode)=>button(targets,label,()=>{
              targets.hidden=true;toggle.setAttribute('aria-expanded','false');options.open(itemKind,item,mode);
            });
            choose(word('Am TV','On TV'),'native');choose(word('Hier','Here'),'local');actions.appendChild(targets);
          }else if(native||local)button(actions,word('▶ Abspielen','▶ Play'),()=>options.open(itemKind,item,native?'native':'local'));
          if(actions.children.length)card.appendChild(actions);
        }
        rail.appendChild(card);
      }
      section.replaceChildren(heading,rail);section.hidden=!rail.children.length;
      host.hidden=!Array.from(sections.values()).some(s=>!s.hidden);
    }
    if(features.catalog===true){
      paint('albums',definitions[0][3],features.randomAlbums===true?(sampleState.items||[]):[]);
      for(const [kind,,,title] of definitions){
        if(kind!=='albums'&&cachedRails.has(kind)&&(kind!=='history'||historyEnabled))paint(kind,title,cachedRails.get(kind));
      }
      if(cachedRails.size)loadStatus.hidden=true;
    }
    function revoked(error){
      if(![401,403,404].includes(error&&error.status))return false;
      if(error.status===404&&error.payload&&error.payload.error&&error.payload.error.code!=='music_disabled')return false;
      if(options.onRevoked)options.onRevoked();return true;
    }
    async function drain(){
      if(busy||disposed||!near)return;busy=true;
      try{
        while((pending||historyPending)&&!disposed&&near){
          const shouldReadCatalog=pending;pending=false;const reload=force;force=false;
          if(shouldReadCatalog){
            let changed=reload,failed=false;
            if(!cachedRails.size){loadStatus.hidden=false;loadStatus.textContent=word('Musik wird geladen …','Loading music …');}
            try{
              const data=await readCatalog(options.backendId,()=>!disposed&&near,()=>api.getMusicPlayback(opts()));
              if(disposed)return;
              if(!data||!near){pending=true;force=force||reload;return;}
              const next=data.playback&&data.playback.libraryRevision;
              changed=changed||next!==revision;revision=next;
            }catch(error){if(disposed||revoked(error))return;failed=true;}
            if(changed){
              if(historyEnabled)historyPending=true;
              // Reuse the one outstanding native catalog worker, sequentially.
              for(const [kind,collection,query,title] of definitions){
                if(!collection)continue;
                if(disposed)return;
                if(!near){pending=true;force=true;return;}
                try{
                  if(kind==='albums'){
                    if(features.randomAlbums!==true||features.albumIdentity!==true)continue;
                    if(!reload&&Array.isArray(sampleState.items)&&(revision===null||revision===sampleState.revision))continue;
                  }
                  const data=await readCatalog(options.backendId,()=>!disposed&&near,
                    ()=>api.getMusicCatalog(collection,opts({...query,offset:0,limit:kind==='albums'?9:12})));
                  if(disposed)return;
                  if(!data){pending=true;force=true;return;}
                  let items=Array.isArray(data.items)?data.items:[];
                  if(kind==='albums'){
                    const seen=new Set();items=items.filter(item=>item&&item.albumId&&!seen.has(item.albumId)&&seen.add(item.albumId)).slice(0,9);
                    sampleState.items=items;sampleState.revision=revision;
                  }
                  cachedRails.set(kind,items);paint(kind,title,items);
                }catch(error){if(disposed||revoked(error))return;revision=null;failed=true;}
              }
            }
            if(!failed)sampleState.catalogRevision=revision;
            loadStatus.hidden=!failed;
            if(failed)loadStatus.textContent=word('Musikkatalog derzeit nicht vollständig verfügbar.','Music catalog is temporarily incomplete.');
          }
          if(historyPending&&near){
            historyPending=false;if(!historyEnabled)continue;
            const title=definitions.find(d=>d[0]==='history')[3];
            try{
              const data=await readCatalog(options.backendId,()=>!disposed&&near,()=>api.getMusicHistory(opts({limit:9})));
              if(disposed)return;
              if(!data){historyPending=true;return;}
              if(data.playbackMode!=='local'||!Array.isArray(data.items))throw Error('Invalid music history');
              const cards=[],seen=new Set();
              for(const item of data.items){
                if(!item||!item.trackId||!item.title)continue;
                cards.push({...item,historyKind:'track'});
                if(item.albumId&&item.album&&!seen.has(item.albumId)){
                  seen.add(item.albumId);cards.push({title:item.album,albumArtist:item.albumArtist||item.artist,albumId:item.albumId,artworkTrackId:item.trackId,historyKind:'album'});
                }
              }
              const items=cards.slice(0,12);cachedRails.set('history',items);paint('history',title,items);
            }catch(error){if(disposed||revoked(error))return;if(!cachedRails.has('history'))paint('history',title,[]);}
          }
        }
      }finally{busy=false;}
    }
    function refreshHistory(){if(disposed||!historyEnabled)return;historyPending=true;void drain();}
    function refresh(reload=false){if(disposed)return;pending=true;force=force||reload;void drain();}
    if(features.catalog===true){
      if(options.createSource)source=options.createSource();
      if(source){
        source.onopen=()=>{if(connected)refresh(true);connected=true;};source.addEventListener('resync',event=>{
          let initial=false;try{initial=JSON.parse(event.data).reason==='initial';}catch(_){}
          if(!initial)refresh(true);
        });
        source.addEventListener('update',e=>{
          let hint;try{hint=JSON.parse(e.data);}catch(_){return;}
          if(!hint||hint.backendId!==options.backendId||!Array.isArray(hint.changedDomains)||!hint.changedDomains.includes('music'))return;
          const domains=hint.changedDomains;
          if(domains.includes('musicCatalog'))refresh(true);
          else if(!domains.includes('musicPlayback'))refresh();
        });
      }
      // The visible library shortcut is lightweight. Native catalog work
      // starts only near this optional bottom rail, never on initial Home
      // entry. Offscreen SSE hints coalesce without provider reads.
      if(!near){
        observer=new global.IntersectionObserver(entries=>{
          if(disposed)return;
          near=entries.some(entry=>entry.target===host&&entry.isIntersecting);
          if(near)void drain();
        },{rootMargin:'160px'});
        observer.observe(host);
      }
      refresh(!cachedRails.size||revision===null);
      if(historyEnabled&&!cachedRails.has('history'))refreshHistory();
    }
    return {refreshHistory,dispose(){disposed=true;if(observer)observer.disconnect();if(coverObserver)coverObserver.disconnect();coverDemand.clear();coverGroups.clear();if(source)source.close();host.hidden=true;host.replaceChildren();}};
  }
  const api=Object.freeze({mount,mountHome,createBrowserOwner});
  global.VdrSuiteMusic=api;
  if(global.VdrSuitePlatform)global.VdrSuitePlatform.registerModule('music',api);
})(window);
