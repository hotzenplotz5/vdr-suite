'use strict';

const assert = require('assert');
const fs = require('fs');
const path = require('path');
const vm = require('vm');

const source = fs.readFileSync(
  path.resolve(__dirname, '..', 'channel-logos.js'), 'utf8'
);
const context = {};
vm.runInNewContext(source, context);

function candidates(name, channelId = '') {
  return Array.from(context.uniqueChannelLogoCandidates(name, channelId));
}

for(const name of ['WDR Fernsehen Bonn','NDR Fernsehen Niedersachsen','MDR Fernsehen Thuringen','BR Fernsehen Sud','rbb Fernsehen Berlin']){
  const paths=candidates(name);
  const generic='/channel-logos/'+name.split(' ')[0].toLowerCase()+'%20fernsehen.png';
  assert(paths.indexOf(generic)>0,name);
}
assert(candidates('Das Erste HD').includes('/channel-logos/das%20erste%20hd.png'));
assert(candidates('Das Erste HD').includes('/channel-logos/das%20erste.svg'));
assert(candidates('ZDFneo HD').includes('/channel-logos/zdf_neo.png'));
assert(candidates('Nick/Comedy Channel').includes(
  '/channel-logos/nick~comedy%20channel.png'
));
assert(candidates('Nick/Comedy Channel').includes(
  '/channel-logos/nick~comedy%20channel.svg'
));
assert.deepStrictEqual(candidates(''), []);
assert.strictEqual(context.channelLogoInitial('ZDF HD'), 'Z');
console.log('channel logo candidates: PASS');

for(const [title,wanted,wrong] of [
  ['SWR Fernsehen Rheinland-Pfalz','swr rp hd','swr bw hd'],
  ['SWR Fernsehen Baden-Württemberg','swr bw hd','swr rp hd'],
  ['rbb Fernsehen Brandenburg','rbb brandenburg hd','rbb berlin hd'],
  ['rbb Fernsehen Berlin','rbb berlin hd','rbb brandenburg hd']
]){
  const urls=candidates(title).map(decodeURIComponent);
  assert(urls.includes('/channel-logos/'+wanted+'.png'));
  assert(!urls.includes('/channel-logos/'+wrong+'.png'));
}
