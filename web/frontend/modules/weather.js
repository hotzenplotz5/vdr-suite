(function(global){
  'use strict';
  const finite=v=>typeof v==='number'&&Number.isFinite(v);
  const degree=v=>finite(v)?Math.round(v)+'°':'—';
  const metric=(v,unit,mult=1)=>finite(v)?Math.round(v*mult)+' '+unit:'—';
  const date=(v,locale,opts)=>finite(v)&&v>0?new Date(v*1000).toLocaleString(locale,opts):'—';
  const icon=p=>{
    const i=String(p&&p.icon||'').toLowerCase();
    if(/thunder|^11/.test(i))return '⛈';
    if(/snow|sleet|^13/.test(i))return '❄';
    if(/rain|drizzle|^09|^10/.test(i))return '🌧';
    if(/fog|mist|^50/.test(i))return '🌫';
    if(/partly|^02/.test(i))return '⛅';
    if(/cloud|^0[34]/.test(i))return '☁';
    if(/clear-night|^01n/.test(i))return '☾';
    if(/clear|sun|^01/.test(i))return '☀';
    return '☁';
  };
  function el(doc,tag,text,cls){
    const e=doc.createElement(tag);if(text!==undefined)e.textContent=text;if(cls)e.className=cls;return e;
  }
  function button(doc,text,fn,cls){
    const b=el(doc,'button',text,cls);b.type='button';b.addEventListener('click',fn);return b;
  }
  function styles(doc){
    if(doc.getElementById('suite-weather-style'))return;
    const s=el(doc,'style');s.id='suite-weather-style';s.textContent=
      '[data-weather-header][hidden],[data-home-zone="weather"][hidden]{display:none!important}'+
      '.suite-weather-header{display:flex;align-items:center;gap:.55rem;border:1px solid #33475b;background:#162638;color:#e5edf7;border-radius:.75rem;padding:.45rem .7rem;cursor:pointer;text-align:left;font:inherit}.suite-weather-header strong{font-size:1.25rem}.suite-weather-icon{font-size:1.6rem;line-height:1}.suite-weather-header small,.suite-weather-card small,.suite-weather-muted{display:block;color:#a6b8cb;font-size:.78rem}'+
      '.suite-weather-title{display:flex;align-items:center;justify-content:space-between;gap:.5rem;padding:.35rem 1rem}.suite-weather-title h3{margin:.25rem 0;color:#e5edf7;font-size:1.15rem}.suite-weather-grid{display:grid;grid-template-columns:repeat(5,minmax(0,1fr));gap:.5rem;padding:0 1rem 1rem}.suite-weather-card{display:flex;flex-direction:column;align-items:center;gap:.32rem;background:#162638;color:#e5edf7;border:1px solid #30445a;border-radius:.65rem;padding:.65rem .2rem;min-width:0;font:inherit;cursor:pointer}.suite-weather-card strong{font-size:1.2rem}.suite-weather-card:focus-visible,.suite-weather-header:focus-visible{outline:2px solid #7dd3fc;outline-offset:2px}'+
      '.suite-weather-detail{grid-column:1/-1;color:#e5edf7;padding:1rem;background:#111e2e;border-radius:.8rem}.suite-weather-detail h3{margin:.2rem 0 .7rem}.suite-weather-current{display:flex;align-items:center;gap:1rem;margin-bottom:1rem}.suite-weather-current .suite-weather-icon{font-size:3rem}.suite-weather-current strong{font-size:2rem}.suite-weather-metrics{display:grid;grid-template-columns:repeat(auto-fit,minmax(8rem,1fr));gap:.6rem;margin-bottom:1rem}.suite-weather-metric{background:#1b2b3d;padding:.65rem;border-radius:.5rem}.suite-weather-hourly{display:flex;gap:.45rem;overflow:auto;padding:.35rem 0 1rem}.suite-weather-hourly>div{min-width:4rem;text-align:center;padding:.5rem;background:#1b2b3d;border-radius:.4rem}.suite-weather-form{display:grid;gap:.65rem;margin-top:.7rem}.suite-weather-form label{display:grid;gap:.25rem}.suite-weather-form input{width:100%;box-sizing:border-box}.suite-weather-form[hidden]{display:none!important}@media(max-width:40rem){.suite-weather-grid{gap:.25rem;padding:0 .45rem .75rem}.suite-weather-card{font-size:.76rem}.suite-weather-card strong{font-size:1rem}.suite-weather-header small{max-width:5rem;overflow:hidden;text-overflow:ellipsis;white-space:nowrap}.suite-weather-header{padding:.35rem}.suite-weather-icon{font-size:1.3rem}}';
    doc.head.appendChild(s);
  }
  // Match Image Gallery's established browser-local presentation preference
  // pattern. No weather data, key, location, or other credentials persisted.
  function preferences(backendId){
    try{
      const p=JSON.parse(global.localStorage.getItem('vdr-suite.weather.display.'+backendId)||'{}');
      return {header:p.header!==false,rail:p.rail!==false};
    }catch(_){return {header:true,rail:true};}
  }
  function savePreferences(backendId,p){
    try{global.localStorage.setItem('vdr-suite.weather.display.'+backendId,JSON.stringify({header:p.header===true,rail:p.rail===true}));}catch(_){}
    if(global.dispatchEvent&&global.CustomEvent)global.dispatchEvent(new global.CustomEvent('vdr-suite:weather-display-changed',{detail:{backendId}}));
  }
  function mount(opts){
    const doc=(opts.header||opts.rail).ownerDocument,locale=opts.locale||'de';
    const en=locale.startsWith('en'),word=(de,enText)=>en?enText:de;
    styles(doc);
    let data=opts.initial,stale=false,home=false,detail=null,disposed=false,busy=false,pending=false,source=null,connected=false;
    const options={backendId:opts.backendId,cache:'no-store'};
    const displayChanged=e=>{if(e.detail&&e.detail.backendId===opts.backendId)paint();};
    if(global.addEventListener)global.addEventListener('vdr-suite:weather-display-changed',displayChanged);
    function valid(v){return v&&v.backendId===opts.backendId&&typeof v.enabled==='boolean'&&(!v.enabled||v.providerAvailable===true);}
    function currentText(p){return p&&p.summary?String(p.summary):word('Wetter','Weather');}
    function paintDays(host,days,interactive=true){
      const grid=el(doc,'div',undefined,'suite-weather-grid');
      days.slice(0,5).forEach(p=>{
        const day=interactive?button(doc,'',()=>opts.open(),'suite-weather-card'):el(doc,'div',undefined,'suite-weather-card');
        day.appendChild(el(doc,'span',date(p.timeStamp,locale,{weekday:'short',day:'numeric'})));
        day.appendChild(el(doc,'span',icon(p),'suite-weather-icon'));
        day.appendChild(el(doc,'strong',degree(p.maxTemperature)));
        day.appendChild(el(doc,'small',degree(p.minTemperature)));
        if(finite(p.precipitationProbability))day.appendChild(el(doc,'small','💧 '+metric(p.precipitationProbability,'%',100)));
        grid.appendChild(day);
      });host.appendChild(grid);
    }
    function paint(){
      if(disposed)return;
      const enabled=valid(data)&&data.enabled, p=enabled?data.current:null,display=preferences(opts.backendId);
      const days=enabled&&Array.isArray(data.daily)?data.daily:[];
      const staleText=stale?word('Letzter verfügbarer Stand','Last available data'):data&&data.refreshPending?word('Aktualisierung ausstehend','Refresh pending'):'';
      if(opts.header){
        opts.header.replaceChildren();opts.header.hidden=!enabled||!p||!display.header;
        if(!opts.header.hidden){
          const b=button(doc,'',opts.open,'suite-weather-header');
          b.setAttribute('aria-label',word('Wetterdetails öffnen','Open weather details'));
          b.appendChild(el(doc,'span',icon(p),'suite-weather-icon'));
          const copy=el(doc,'span');copy.appendChild(el(doc,'strong',degree(p.temperature)));
          copy.appendChild(el(doc,'small',(data.city||currentText(p))+(stale?' · *':'')));
          b.title=[currentText(p),staleText].filter(Boolean).join(' · ');
          b.appendChild(copy);opts.header.appendChild(b);
        }
      }
      if(opts.rail){
        opts.rail.replaceChildren();opts.rail.hidden=!enabled||!home||!days.length||!display.rail;
        if(!opts.rail.hidden){
          const title=el(doc,'div',undefined,'suite-weather-title');
          title.appendChild(el(doc,'h3',word('Wettervorhersage','Weather forecast')));
          title.appendChild(el(doc,'small',[data.city,staleText].filter(Boolean).join(' · '),'suite-weather-muted'));
          opts.rail.appendChild(title);paintDays(opts.rail,days);
        }
      }
      if(detail&&enabled){
        const panel=el(doc,'article',undefined,'suite-weather-detail');
        panel.appendChild(el(doc,'h3',[word('Wetter','Weather'),data.city].filter(Boolean).join(' · ')));
        if(staleText)panel.appendChild(el(doc,'p',staleText,'suite-weather-muted'));
        if(p){
          const current=el(doc,'div',undefined,'suite-weather-current');
          current.appendChild(el(doc,'span',icon(p),'suite-weather-icon'));
          const copy=el(doc,'div');copy.appendChild(el(doc,'strong',degree(p.temperature)));
          copy.appendChild(el(doc,'p',currentText(p)+' · '+word('Gefühlt ','Feels like ')+degree(p.apparentTemperature)));
          copy.appendChild(el(doc,'small',date(p.timeStamp,locale,{dateStyle:'short',timeStyle:'short'})+(data.currentIsForecast?' · '+word('Vorhersage','Forecast'):''),'suite-weather-muted'));
          current.appendChild(copy);panel.appendChild(current);
          const metrics=el(doc,'div',undefined,'suite-weather-metrics');
          [[word('Wind','Wind'),metric(p.windSpeed,'km/h')],[word('Luftfeuchte','Humidity'),metric(p.humidity,'%',100)],[word('Luftdruck','Pressure'),metric(p.pressure,'hPa')],[word('Sichtweite','Visibility'),metric(p.visibility,'km')],[word('Sonnenaufgang','Sunrise'),date(p.sunrise,locale,{hour:'2-digit',minute:'2-digit'})],[word('Sonnenuntergang','Sunset'),date(p.sunset,locale,{hour:'2-digit',minute:'2-digit'})]].forEach(([name,value])=>{
            const item=el(doc,'div',undefined,'suite-weather-metric');item.appendChild(el(doc,'small',name,'suite-weather-muted'));item.appendChild(el(doc,'strong',value));metrics.appendChild(item);
          });panel.appendChild(metrics);
        }
        panel.appendChild(el(doc,'h3',word('Nächste 48 Stunden','Next 48 hours')));
        const hours=el(doc,'div',undefined,'suite-weather-hourly');
        (Array.isArray(data.hourly)?data.hourly:[]).slice(0,16).forEach(p=>{
          const item=el(doc,'div');item.appendChild(el(doc,'small',date(p.timeStamp,locale,{weekday:'short',hour:'2-digit',minute:'2-digit'})));
          item.appendChild(el(doc,'div',icon(p),'suite-weather-icon'));item.appendChild(el(doc,'strong',degree(p.temperature)));
          if(finite(p.precipitationProbability))item.appendChild(el(doc,'small','💧 '+metric(p.precipitationProbability,'%',100)));hours.appendChild(item);
        });panel.appendChild(hours);
        panel.appendChild(el(doc,'h3',word('5-Tage-Vorhersage','5-day forecast')));
        paintDays(panel,days,false);
        detail.replaceChildren(panel);
      }
    }
    async function refresh(){
      if(disposed)return;pending=true;if(busy)return;busy=true;
      try{
        while(pending&&!disposed){
          pending=false;
          try{
            const next=await opts.api.getWeatherForecast(options);
            if(disposed)return;if(!valid(next))throw Error('Invalid forecast');
            data=next;stale=false;opts.onEnabled(data.enabled);
          }catch(error){
            if(disposed)return;
            if([401,403,404].includes(error.status)){data=null;opts.onEnabled(false);}
            else stale=true;
          }
          paint();
        }
      }finally{busy=false;}
    }
    if(opts.createSource)source=opts.createSource();
    if(source){
      source.onopen=()=>{if(connected)void refresh();connected=true;};
      source.addEventListener('resync',e=>{try{if(JSON.parse(e.data).reason==='initial')return;}catch(_){}void refresh();});
      source.addEventListener('update',e=>{
        let hint;try{hint=JSON.parse(e.data);}catch(_){return;}
        if(hint&&hint.backendId===opts.backendId&&Array.isArray(hint.changedDomains)&&hint.changedDomains.includes('weather'))void refresh();
      });
    }
    paint();
    return {backendId:opts.backendId,refresh,setView(showHome,host){home=showHome;detail=host;paint();},
      dispose(){disposed=true;if(global.removeEventListener)global.removeEventListener('vdr-suite:weather-display-changed',displayChanged);if(source)source.close();for(const host of [opts.header,opts.rail])if(host){host.hidden=true;host.replaceChildren();}detail=null;}};
  }
  function renderSettings(card,opts){
    const doc=card.ownerDocument,en=String(opts.locale||'').startsWith('en'),word=(de,english)=>en?english:de;
    styles(doc);
    let activation=opts.activation,busy=false,config=null;
    const status=el(doc,'p');status.setAttribute('role','status');
    const toggle=button(doc,'',toggleActivation),form=el(doc,'div',undefined,'suite-weather-form');
    const info=el(doc,'p',undefined,'suite-weather-muted');
    const input=(name,type)=>{
      const label=el(doc,'label',name),field=el(doc,'input');field.type=type;
      label.appendChild(field);form.appendChild(label);return field;
    };
    const key=input('OpenWeatherMap API-Key','password');key.autocomplete='new-password';key.maxLength=99;
    const link=el(doc,'a',word('API-Key erstellen','Create API key'));link.href='https://home.openweathermap.org/api_keys';link.target='_blank';link.rel='noopener noreferrer';form.appendChild(link);
    const city=input(word('Stadt','City'),'text');city.maxLength=99;
    const lat=input(word('Breitengrad','Latitude'),'number');lat.step='any';lat.min=-90;lat.max=90;
    const lon=input(word('Längengrad','Longitude'),'number');lon.step='any';lon.min=-180;lon.max=180;
    const interval=input(word('Aktualisierungsintervall (Minuten)','Update interval (minutes)'),'number');interval.min=10;interval.max=1440;interval.step=1;
    const save=button(doc,word('Speichern','Save'),saveSettings);form.appendChild(info);form.appendChild(save);
    card.appendChild(el(doc,'h3',word('Wetter','Weather')));card.appendChild(status);card.appendChild(toggle);card.appendChild(form);
    const display=el(doc,'div');display.appendChild(el(doc,'h4',word('Darstellung in diesem Browser','Display in this browser')));
    const pref=preferences(opts.backendId);
    function check(name,value){
      const label=el(doc,'label',name),field=el(doc,'input');field.type='checkbox';field.checked=value;label.appendChild(field);display.appendChild(label);return field;
    }
    const showHeader=check(word('Aktuelles Wetter im Kopfbereich','Current weather in header'),pref.header);
    const showRail=check(word('Wettervorhersage auf Media Home','Weather forecast on Media Home'),pref.rail);
    function updateDisplay(){savePreferences(opts.backendId,{header:showHeader.checked,rail:showRail.checked});}
    showHeader.addEventListener('change',updateDisplay);showRail.addEventListener('change',updateDisplay);
    card.appendChild(display);
    const options={backendId:opts.backendId,cache:'no-store'};
    function notify(){if(global.dispatchEvent&&global.CustomEvent)global.dispatchEvent(new global.CustomEvent('vdr-suite:weather-activation-changed',{detail:{backendId:opts.backendId}}));}
    function controls(){
      toggle.disabled=busy||!activation||activation.installationState==='absent';
      toggle.textContent=activation.desiredEnabled?word('Deaktivieren','Disable'):word('Aktivieren','Enable');
      form.hidden=!activation.desiredEnabled;display.hidden=!activation.desiredEnabled;
      for(const field of [key,city,lat,lon,interval,save])field.disabled=busy||!config;
    }
    function apply(c){
      config=c||null;key.value='';
      if(config){
        key.placeholder=config.apiKeyConfigured?word('Hinterlegt · leer lassen zum Behalten','Configured · leave blank to keep'):word('API-Key eingeben','Enter API key');
        city.value=config.city||'';lat.value=finite(config.latitude)?String(config.latitude):'';lon.value=finite(config.longitude)?String(config.longitude):'';
        interval.value=String(config.updateInterval);
        info.textContent=config.refreshPending?word('Wetteraktualisierung ausstehend.','Weather refresh pending.'):word('Ein gespeicherter Schlüssel wird nicht angezeigt.','Stored key is not displayed.');
      }
      controls();
    }
    async function read(){
      if(!activation.desiredEnabled){apply(null);status.textContent=word('Deaktiviert','Disabled');return;}
      try{
        const data=await opts.api.getWeatherSettings(options);
        if(data.backendId!==opts.backendId)throw Error('backend mismatch');
        apply(data.configurationAvailable===true?data.config:null);
        status.textContent=config?word('Weatherforecast verbunden','Weatherforecast connected'):word('Native Konfigurationsschnittstelle nicht verfügbar.','Native configuration service unavailable.');
      }catch(_){apply(null);status.textContent=word('Weatherforecast derzeit nicht verfügbar.','Weatherforecast unavailable.');}
    }
    async function toggleActivation(){
      if(busy)return;busy=true;controls();
      try{activation=await opts.setActivation(activation.revision,!activation.desiredEnabled);notify();await read();}
      catch(_){try{activation=await opts.readActivation();await read();}catch(_){}status.textContent=word('Aktivierungsänderung nicht bestätigt.','Activation change not confirmed.');}
      finally{busy=false;controls();}
    }
    async function saveSettings(){
      if(busy||!config)return;
      const changed=city.value!==String(config.city||'')||lat.value!==String(config.latitude??'')||lon.value!==String(config.longitude??'');
      const latitude=Number(lat.value),longitude=Number(lon.value),minutes=Number(interval.value);
      if((changed&&(!lat.value.trim()||!lon.value.trim()||!finite(latitude)||latitude< -90||latitude>90||!finite(longitude)||longitude< -180||longitude>180))||
          !Number.isInteger(minutes)||minutes<10||minutes>1440||(key.value&&!/^[A-Za-z0-9]{1,99}$/.test(key.value))){
        status.textContent=word('Bitte Eingaben prüfen.','Check the input values.');return;
      }
      const payload={location:changed?{city:city.value,latitude,longitude}:null,updateInterval:minutes===config.updateInterval?null:minutes,apiKey:key.value||null};
      const session=global.VdrSuiteBrowserSession;busy=true;controls();key.value='';
      try{
        const result=await opts.api.saveWeatherSettings({...options,headers:session&&session.csrfHeaders?session.csrfHeaders():{}},payload);
        if(result.backendId!==opts.backendId||result.applied!==true)throw Error('not applied');
        apply(result.config);notify();
        status.textContent=word('Gespeichert. Wetterabruf erfolgt durch das Plugin.','Saved. The plugin refreshes the weather.');
      }catch(_){await read();notify();status.textContent=word('Speicherung nicht bestätigt. Aktuellen Status prüfen.','Save not confirmed. Check current status.');}
      finally{payload.apiKey=null;busy=false;controls();}
    }
    controls();void read();
  }
  const api=Object.freeze({mount,renderSettings});
  global.VdrSuiteWeather=api;
  if(global.VdrSuitePlatform)global.VdrSuitePlatform.registerModule('weather',api);
})(window);
