// Candidate order of IPTV channel logos: local first, cached catalog logo last.
const assert=require('assert'),fs=require('fs'),vm=require('vm');
function run(title,iptv,catalog){
  const seen=[];
  const node=()=>({style:{},classList:{add(){},remove(){}},children:[],listeners:{},
    appendChild(c){this.children.push(c);},remove(){},addEventListener(n,f){this.listeners[n]=f;}});
  const doc={createElement(tag){const n=node();if(tag==='img')Object.defineProperty(n,'src',{
    set(v){seen.push(v);},get(){return seen[seen.length-1];}});n.tag=tag;return n;}};
  const context={document:doc,addText:n=>n,encodeURIComponent};
  vm.createContext(context);
  vm.runInContext(fs.readFileSync('web/frontend/channel-logos.js','utf8'),context);
  const frame=context.createChannelLogoElement(title,'',iptv,catalog);
  const image=frame.children.find(c=>c.tag==='img');
  for(let i=0;i<40&&image&&image.listeners.error;++i){const before=seen.length;image.listeners.error();if(seen.length===before)break;}
  return seen;
}
const logo='/api/v1/addons/iptv/catalog-logo?backendId=local&name=12345.png';
const seen=run('ZDF',true,logo);
assert.equal(seen[seen.length-1],logo);
assert.equal(seen[seen.length-2],'/channel-logos/iptv/zdf.png');
assert(seen.length>2,'local candidates stay first');
for(const bad of ['https://i.imgur.com/a.png','/api/v1/addons/iptv/catalog-logo?backendId=local&name=../x.png','/channel-logos/iptv/catalog/12345.png','/api/v1/addons/iptv/catalog-logo?backendId=local&name=12345.png&x=1',''])
  assert.equal(run('ZDF',true,bad).pop(),'/channel-logos/iptv/zdf.png');
assert(!run('ZDF',false,logo).includes(logo));
console.log('IPTV catalog logo candidate order: PASS');
