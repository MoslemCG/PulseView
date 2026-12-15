import test from 'node:test';
import assert from 'node:assert/strict';
import {leaf,split,leaves,find,parent,groupRoot,equalizeGroup,divide,remove,swap,minSize,validateLayout,validatePreset,clone,UndoStack,MIN_PANE,GUTTER} from '../ui/core/layout.js';
import {makeWidget,safeWidget,BASE_METRICS,metricMap} from '../ui/core/catalog.js';
import {builtins,firstSession,cleanSettings} from '../ui/core/presets.js';
import {HistoryStore} from '../ui/core/history.js';
import {rangeBytes,rangeDuration} from '../ui/core/traffic.js';
import {format,formatText,esc} from '../ui/core/util.js';
import {niceMax,decimate,rgba,axisLabel} from '../ui/core/charts.js';
import {demoCatalog,demoSample} from '../ui/core/demo.js';
import {requiredMetrics} from '../ui/core/widgets.js';

const widget=id=>makeWidget(id);
test('a new workspace is exactly one configurable leaf',()=>{const p=firstSession();assert.equal(leaves(p.layout).length,1);validatePreset(p);});
test('a leaf splits horizontally without losing its widget or ID',()=>{const a=leaf(widget('cpu.usage'));const r=divide(a,a.id,'x');assert.equal(r.axis,'x');assert.deepEqual(r.a,a);assert.equal(r.b.widget,null);assert.equal(leaves(r).length,2);});
test('nested splits form independent, deliberately misaligned boundaries',()=>{const a=leaf();let r=divide(a,a.id,'x');r=divide(r,r.a.id,'y');r=divide(r,r.b.id,'y');r.a.ratio=.24;r.b.ratio=.73;assert.notEqual(r.a.ratio,r.b.ratio);assert.equal(leaves(r).length,4);validateLayout(r);});
test('mutations do not rewrite the previous source tree',()=>{const a=leaf(widget('cpu.usage'));const before=JSON.stringify(a);divide(a,a.id,'y');assert.equal(JSON.stringify(a),before);});
test('lookup returns nodes and direct parents',()=>{const a=leaf(),b=leaf(),r=split('x',a,b);assert.equal(find(r,a.id),a);assert.equal(parent(r,b.id),r);assert.equal(find(r,'not-found'),null);});
test('remove promotes the complete sibling subtree',()=>{const a=leaf(),b=split('y',leaf(),leaf()),r=split('x',a,b);assert.deepEqual(remove(r,a.id),b);});
test('clearing the final root retains one empty cell',()=>{const a=leaf(widget('memory.used'));assert.deepEqual(remove(a,a.id),leaf(null,a.id));});
test('swap changes widgets, not pane IDs, ratios or positions',()=>{const a=leaf(widget('cpu.usage')),b=leaf(widget('gpu.3d')),r=split('y',a,b,.3);const result=swap(r,a.id,b.id);assert.equal(result.ratio,.3);assert.equal(result.a.id,a.id);assert.equal(result.a.widget.metric,'gpu.3d');assert.equal(r.a.widget.metric,'cpu.usage');});
test('recursive minimum size sums only along each local split axis',()=>{const r=split('x',leaf(),split('y',leaf(),leaf()));assert.deepEqual(minSize(r),{width:MIN_PANE.width*2+GUTTER,height:MIN_PANE.height*2+GUTTER});});
test('duplicate IDs are rejected',()=>{assert.throws(()=>validateLayout(split('x',leaf(null,'a'),leaf(null,'a'))));});
test('path-like node/preset IDs are rejected before native I/O',()=>{assert.throws(()=>validateLayout(leaf(null,'../escape')));assert.throws(()=>validatePreset({...firstSession(),id:'../escape'}));});
test('invalid axes, ratios, nonobjects and missing children are rejected',()=>{for(const axis of ['z',null,2])assert.throws(()=>validateLayout(split(axis,leaf(),leaf())));for(const ratio of [0,1,NaN,Infinity,-1])assert.throws(()=>validateLayout(split('x',leaf(),leaf(),ratio)));assert.throws(()=>validateLayout({kind:'split',id:'x',axis:'x',ratio:.5,a:leaf()}));});
test('depth limit rejects pathological linked trees',()=>{let r=leaf();for(let i=0;i<34;i++)r=split('x',r,leaf());assert.throws(()=>validateLayout(r),/depth/i);});
test('128 panes are valid; pane 129 is rejected',()=>{function balanced(n){return n===1?leaf():split(n%3?'x':'y',balanced(n/2),balanced(n/2));}const r=balanced(128);validateLayout(r);assert.equal(leaves(r).length,128);assert.throws(()=>divide(r,leaves(r)[0].id,'y'));});
test('every shipped preset validates and serializes without transient focus state',()=>{for(const p of builtins()){validatePreset(p);const q=JSON.parse(JSON.stringify(p));assert.deepEqual(q,p);assert.equal('focused' in p,false);}});
test('unsupported schemas and invalid widget arrays are rejected',()=>{assert.throws(()=>validatePreset({...firstSession(),schemaVersion:2}));assert.throws(()=>validateLayout(leaf([])));assert.throws(()=>validatePreset({...firstSession(),settings:[]}));});
test('undo and redo preserve complete layout snapshots',()=>{const u=new UndoStack();const a=leaf(),b=divide(a,a.id,'x');u.push(a);assert.deepEqual(u.undo(b),a);assert.deepEqual(u.redo(a),b);u.push(b);assert.equal(u.redoItems.length,0);});
test('undo stack is bounded and does not share mutable references',()=>{const u=new UndoStack(2);const a=leaf();u.push(a);a.widget=widget('cpu.usage');assert.equal(u.undoItems[0].widget,null);u.push(leaf());u.push(leaf());assert.equal(u.undoItems.length,2);});
test('refresh, history and opacity are bounded; recovery remains possible',()=>{const s=cleanSettings({refreshSeconds:0,opacity:0,retentionSeconds:99999,theme:'<script>'});assert.equal(s.refreshSeconds,.25);assert.equal(s.opacity,.25);assert.equal(s.retentionSeconds,3600);assert.equal(s.theme,'midnight');});
test('widget sanitization bounds settings and invalid CSS color overrides',()=>{const w=safeWidget({type:'unknown',historySeconds:1,lineColor:'url(http://example)',coreColumns:4.8,metrics:[1,'cpu.usage'],fixedMin:9,fixedMax:2});assert.equal(w.type,'metric');assert.equal(w.historySeconds,15);assert.equal(w.lineColor,'');assert.equal(w.coreColumns,4);assert.equal(w.fixedMax,10);assert.deepEqual(w.metrics,['cpu.usage']);});
test('an empty imported comparison gets a safe initial series',()=>assert.deepEqual(safeWidget({type:'comparison',metrics:[]}).metrics,['cpu.usage']));
test('history uses real timestamps and retains explicit unavailable gaps',()=>{const h=new HistoryStore();h.add({timestamp:1000,values:{a:8}});h.add({timestamp:3000,values:{a:null}});assert.deepEqual(h.get('a'),[{t:1000,v:8},{t:3000,v:null}]);assert.equal(h.value('a'),null);});
test('invalid values never become fabricated zero',()=>{const h=new HistoryStore();h.add({timestamp:100,values:{a:NaN,b:Infinity,c:'5'}});for(const key of ['a','b','c','unknown'])assert.equal(h.value(key),null);});
test('history is bounded by both age and point count',()=>{const h=new HistoryStore(1,3);for(let i=0;i<20;i++)h.add({timestamp:i*300,values:{a:i}});assert.ok(h.series.get('a').length<=3);assert.equal(h.value('a'),19);h.clear();assert.equal(h.series.size,0);});
test('units preserve bits versus bytes and GiB versus decimal MB/s',()=>{assert.equal(formatText(125e6,'B/s','Mbps',0),'1000 Mbps');assert.equal(formatText(125e6,'B/s','MB/s',0),'125 MB/s');assert.equal(formatText(24*2**30,'bytes','GiB'),'24.0 GiB');assert.equal(formatText(null,'bytes'),'—');});
test('rate auto mode is bytes, scaled, never below KB/s; bits mode scales from Kbps',()=>{assert.equal(formatText(30e6,'B/s'),'30.0 MB/s');assert.equal(formatText(512,'B/s'),'0.5 KB/s');assert.equal(formatText(0,'B/s'),'0.0 KB/s');assert.equal(formatText(125e6,'B/s','bits'),'1.0 Gbps');assert.equal(formatText(2000,'B/s','bits'),'16.0 Kbps');assert.equal(formatText(10,'B/s','bits'),'0.1 Kbps');assert.equal(formatText(2048,'bytes'),'2.0 KiB');});
test('HTML labels are escaped before insertion',()=>assert.equal(esc('<script a="x">&'), '&lt;script a=&quot;x&quot;&gt;&amp;'));
test('nice axis maximum follows 1/2/5 progression',()=>{assert.equal(niceMax(78e6),100e6);assert.equal(niceMax(201),500);assert.equal(niceMax(0),1);});
test('chart envelope retains short spikes and missing samples',()=>{const pts=Array.from({length:1000},(_,t)=>({t,v:t===405?999:t===700?null:1}));const d=decimate(pts,80);assert.ok(d.some(p=>p.v===999));assert.ok(d.some(p=>p.v===null));assert.ok(d.length<pts.length);});
test('a dense trace ends on the headline sample, even between two extrema',()=>{
    const points=[3,1,7,5,12,10,11].map((v,t)=>({t,v}));
    assert.deepEqual(decimate(points,2,t=>t<4?0:1).map(p=>p.v),[3,1,7,12,10,11]);
    const flat=points.map(p=>({...p,v:11}));
    assert.equal(decimate(flat,2).at(-1),flat.at(-1));
});
test('fractional capacity and rate ticks use the displayed units',()=>{
    assert.equal(axisLabel(11.75*2**30,'bytes','auto'),'11.75 GiB');
    assert.equal(axisLabel(12*2**30,'bytes','auto'),'12 GiB');
    assert.equal(axisLabel(125000,'B/s','MB/s'),'0.125 MB/s');
    assert.equal(axisLabel(31250,'B/s','Mbps'),'0.25 Mbps');
    assert.equal(axisLabel(250,'B/s','auto'),'0.25 KB/s');
});
test('headline and hover share one sample per timestamp and recover from clock changes',()=>{
    const h=new HistoryStore();
    for (const [timestamp,a] of [[1000,9],[1000,8],[900,7]]) {
        h.add({timestamp,values:{a}});
        assert.deepEqual(h.get('a'),[{t:timestamp,v:a}]);
        assert.equal(h.value('a'),a);
    }
    h.add({timestamp:1200,values:{b:5}});
    assert.equal(h.value('a'),null);
});
test('Internet is explicit, uses separate histories and preserves the network pair',()=>{
    const original=makeWidget('net.download','network');
    const metrics=['net.adapter.A.download','net.adapter.A.upload'];
    for (const flag of [undefined,false,1,'true',true]) {
        const w=safeWidget({...original,metrics,internetOnly:flag});
        assert.deepEqual(requiredMetrics(w,metricMap()),flag===true?['net.internet.download','net.internet.upload','net.internet.received','net.internet.sent']:metrics);
        assert.deepEqual(w.metrics,metrics);
    }
    assert.deepEqual(requiredMetrics(original,metricMap()),['net.download','net.upload','net.received','net.sent']);
});
test('traffic duration rounds once before converting to compact minutes and seconds',()=>{
    for (const [ms,text] of [[250,'<1s'],[7999,'8s'],[59999,'1m'],[88000,'1m28s'],[3552000,'59m12s'],[3600000,'60m']])
        assert.equal(rangeDuration(ms),text);
});
test('selected traffic uses sample durations, clips edges and preserves exact filtered totals',()=>{
    const h=new HistoryStore(), id='net.internet.download';
    const add=(timestamp,seconds,rate)=>h.add({timestamp,internetSeconds:seconds,elapsedSeconds:1,values:{[id]:rate}});
    add(0,0,null);
    add(1020,1,1000);
    add(1510,.5,4000);
    add(1510,.5,2000);
    const points=h.get(id);
    assert.deepEqual(rangeBytes(points,0,1510),{bytes:2000,partial:false});
    assert.deepEqual(rangeBytes(points,510,1265),{bytes:1000,partial:false});
    assert.deepEqual(rangeBytes(points,0,510),{bytes:500,partial:false});
});
test('traffic gaps are not backfilled and idle windows remain distinguishable',()=>{
    const h=new HistoryStore(), id='net.upload';
    for (const [timestamp,v] of [[1000,100],[2000,null],[3000,0],[9000,200]])
        h.add({timestamp,elapsedSeconds:1,values:{[id]:v}});
    assert.deepEqual(rangeBytes(h.get(id),0,9000),{bytes:300,partial:true});
    assert.deepEqual(rangeBytes(h.get(id),1000,2000),{bytes:null,partial:true});
    assert.deepEqual(rangeBytes(h.get(id),2000,3000),{bytes:0,partial:false});
    assert.deepEqual(rangeBytes(h.get(id),3000,8000),{bytes:null,partial:true});
});
test('gradient hex parsing is bounded and deterministic',()=>{assert.equal(rgba('#ff0080',.3),'rgba(255,0,128,0.3)');assert.equal(rgba('#abc',1),'rgba(170,187,204,1)');});
test('catalog metric IDs are unique',()=>assert.equal(new Set(BASE_METRICS.map(m=>m.id)).size,BASE_METRICS.length));
test('all-core subscription includes every logical processor',()=>{const catalog=new Map(demoCatalog().metrics.map(m=>[m.id,m]));assert.equal(requiredMetrics(makeWidget('cpu.usage','cores'),catalog).length,24);});
test('VRAM subscription includes capacity and headroom dependencies',()=>{assert.deepEqual(requiredMetrics(makeWidget('gpu.vram.used'),metricMap()),['gpu.vram.used','gpu.vram.total','gpu.vram.free','gpu.vram.percent']);});
test('browser simulation marks CUDA unavailable instead of equating general GPU busy to CUDA',()=>{assert.equal(demoCatalog().metrics.find(m=>m.id==='gpu.cuda').available,false);assert.equal(demoSample(100000).values['gpu.cuda'],null);});
test('manual core columns are floored and bounded',()=>{assert.equal(safeWidget({type:'cores',coreColumns:6.7}).coreColumns,6);assert.equal(safeWidget({type:'cores',coreColumns:99}).coreColumns,32);assert.equal(safeWidget({type:'cores'}).coreColumns,0);});
test('equalize sizes every cell of a same-axis run and leaves other directions alone',()=>{const A=leaf(null,'A'),B=leaf(null,'B'),C=leaf(null,'C'),D=leaf(null,'D'),E=leaf(null,'E');const col=split('y',D,E,.8,'col'),inner=split('x',B,col,.7,'inner'),row=split('x',A,inner,.2,'row'),t=split('y',row,C,.3,'top');assert.equal(groupRoot(t,'B').id,'row');assert.equal(groupRoot(t,'D').id,'col');equalizeGroup(t,'A');assert.ok(Math.abs(find(t,'row').ratio-1/3)<1e-9);assert.equal(find(t,'inner').ratio,.5);assert.equal(find(t,'col').ratio,.8);assert.equal(find(t,'top').ratio,.3);equalizeGroup(t,'E');assert.equal(find(t,'col').ratio,.5);assert.equal(find(t,'row').ratio,1/3);});
test('gutter-aware equalize gives identical pixel sizes',()=>{const t=split('x',leaf(null,'A'),split('x',leaf(null,'B'),leaf(null,'C'),.8,'in'),.5,'out'),L=906;equalizeGroup(t,'A',L);const o=find(t,'out'),i=find(t,'in'),a=o.ratio*(L-GUTTER),rest=L-GUTTER-a,b=i.ratio*(rest-GUTTER),c=rest-GUTTER-b;assert.ok(Math.abs(a-b)<1e-9&&Math.abs(b-c)<1e-9);assert.equal(equalizeGroup(leaf(null,'solo'),'solo'),false);});
test('widget history 0 follows the app setting; the old 120 default migrates to follow',()=>{assert.equal(makeWidget().historySeconds,0);assert.equal(safeWidget({historySeconds:120}).historySeconds,0);assert.equal(safeWidget({historySeconds:300}).historySeconds,300);assert.equal(safeWidget({historySeconds:5}).historySeconds,15);});
