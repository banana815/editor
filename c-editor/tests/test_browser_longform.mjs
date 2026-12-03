// Real WASM writing workflows in a fresh browser profile and isolated /notes.
// Fixture seeding and assertions use FS/IndexedDB; all edits use production UI.
import assert from 'node:assert/strict';
import {browserTools} from './browser_tools.mjs';
import {checkBookCollection} from './browser_book_collection.mjs';
import {crc32,unzip} from './browser_zip.mjs';
import {checkRichWord} from './browser_word.mjs';
import {checkSavedFilters} from './browser_saved_filters.mjs';
import {checkArticleSort} from './browser_article_sort.mjs';
import {checkHeadingSearch} from './browser_heading_search.mjs';
import {checkOutlineSections} from './browser_outline_sections.mjs';
import {checkEpubDownload} from './browser_epub.mjs';
import {createHash} from 'node:crypto';
import {spawn} from 'node:child_process';
import {mkdtemp,readFile,writeFile,rm,mkdir} from 'node:fs/promises';
import {createServer} from 'node:http';
import {tmpdir} from 'node:os';
import {deflateSync} from 'node:zlib';
import {join,extname,resolve,sep} from 'node:path';

const build=resolve(process.argv[2]||'c-editor/build-web');
const executable=process.argv[3]||process.env.CHROME_BIN||
    (process.platform==='darwin'?'/Applications/Google Chrome.app/Contents/MacOS/Google Chrome':'chromium');
const cpuThrottle=Number(process.env.EDITOR_TEST_CPU_THROTTLE||1);
assert.ok(Number.isFinite(cpuThrottle)&&cpuThrottle>=1&&cpuThrottle<=20);
const profile=await mkdtemp(join(tmpdir(),'notelab-longform-browser-'));
const sleep=ms=>new Promise(resolve=>setTimeout(resolve,ms));
async function until(fn,label,timeout=45000) {
    const end=Date.now()+timeout;let last;
    while(Date.now()<end) {try {const value=await fn();if(value)return value;}catch(error){last=error;}await sleep(50);}
    throw new Error(`Timed out: ${label}${last?` (${last.message})`:''}`);
}
const artifactNames=['notelab.html','notelab.js','notelab.wasm','notelab.data'];
const hashes=async()=>Object.fromEntries(await Promise.all(artifactNames.map(async name=>
    [name,createHash('sha256').update(await readFile(join(build,name))).digest('hex')])));
const proof={started:new Date().toISOString(),cpuThrottle,artifacts:await hashes(),checks:[],screenshots:[]};
const server=createServer(async(req,res)=>{
    try {
        if(req.url==='/favicon.ico'){res.writeHead(204);res.end();return;}
        const path=resolve(build,'.'+new URL(req.url,'http://localhost').pathname);
        if(!path.startsWith(build+sep))throw Error('outside build directory');
        const data=await readFile(path);
        res.setHeader('Content-Type',({'.html':'text/html','.js':'text/javascript','.wasm':'application/wasm'})[extname(path)]||'application/octet-stream');
        res.end(data);
    }catch{res.writeHead(404);res.end('Not found');}
});
await new Promise(resolve=>server.listen(0,'127.0.0.1',resolve));
const origin=`http://127.0.0.1:${server.address().port}`;
const chrome=spawn(executable,['--headless=new','--no-first-run','--no-default-browser-check',
    '--disable-background-timer-throttling','--disable-backgrounding-occluded-windows','--disable-renderer-backgrounding',
    '--remote-debugging-port=0',`--user-data-dir=${profile}`,'--window-size=1100,760',
    '--use-angle=swiftshader','--enable-unsafe-swiftshader','about:blank'],{stdio:['ignore','ignore','pipe']});
let browserError,stderr='',ws,cdp,evaluate,browserClosed=false;
const browserFinished=new Promise(resolve=>chrome.once('close',()=>{browserClosed=true;resolve();}));
chrome.on('error',error=>{browserError=error;});
chrome.stderr.on('data',data=>{stderr=(stderr+data).slice(-6000);});
const pending=new Map(),exceptions=[],dialogs=[];
const alpha='/notes/000 Outline.json',beta='/notes/001 Images.json',restored='/notes/002 Restored.json';
const catalogPath='/notes/.notelab-writing/catalog.json';
const recoveryRoot='/notes/.notelab-writing';
try {
    const port=await until(async()=>{
        if(browserError)throw browserError;
        return Number((await readFile(join(profile,'DevToolsActivePort'),'utf8')).split('\n')[0]);
    },'browser debugging endpoint');
    const tabs=await(await fetch(`http://127.0.0.1:${port}/json/list`)).json();
    ws=new WebSocket(tabs.find(tab=>tab.type==='page'&&tab.url==='about:blank').webSocketDebuggerUrl);
    await new Promise((resolve,reject)=>{ws.onopen=resolve;ws.onerror=reject;});
    let id=0;
    ws.onmessage=e=>{
        const message=JSON.parse(e.data);
        if(message.id){const request=pending.get(message.id);pending.delete(message.id);
            if(message.error)request?.reject(message.error);else request?.resolve(message.result);
        }else if(message.method==='Runtime.exceptionThrown')exceptions.push(message.params.exceptionDetails);
        else if(message.method==='Page.javascriptDialogOpening')dialogs.push(message.params);
    };
    cdp=(method,params={})=>new Promise((resolve,reject)=>{
        const requestId=++id;
        const timer=setTimeout(()=>{pending.delete(requestId);reject(Error(`CDP timeout: ${method}`));},20000);
        pending.set(requestId,{resolve:value=>{clearTimeout(timer);resolve(value);},reject:error=>{clearTimeout(timer);reject(error);}});
        ws.send(JSON.stringify({id:requestId,method,params}));
    });
    evaluate=async expression=>{
        const result=await cdp('Runtime.evaluate',{expression,returnByValue:true,awaitPromise:true});
        if(result.exceptionDetails)throw Error(JSON.stringify(result.exceptionDetails));
        return result.result.value;
    };
    const rendered=()=>evaluate('new Promise(resolve=>requestAnimationFrame(()=>requestAnimationFrame(()=>resolve(true))))');
    const ready=async()=>{
        await until(()=>evaluate("typeof FS!=='undefined'&&document.getElementById('status').hidden&&!!Module.editorInputArea&&!!Module.editorInputUpdate"),'application ready');
        await rendered();
    };
    async function reload(){
        const previous=(await cdp('Page.getFrameTree')).frameTree.frame.loaderId;
        await cdp('Page.reload');
        await until(async()=>(await cdp('Page.getFrameTree')).frameTree.frame.loaderId!==previous,'new document after reload');
        await cdp('Page.bringToFront');await ready();
    }
    async function key(key,code,virtual,modifiers=0){
        const held=[[1,'Alt','AltLeft',18],[2,'Control','ControlLeft',17],[4,'Meta','MetaLeft',91],[8,'Shift','ShiftLeft',16]].filter(([mask])=>modifiers&mask);
        for(const[,key,code,v]of held)await cdp('Input.dispatchKeyEvent',{type:'rawKeyDown',key,code,windowsVirtualKeyCode:v,modifiers});
        await cdp('Input.dispatchKeyEvent',{type:'rawKeyDown',key,code,windowsVirtualKeyCode:virtual,modifiers});
        await cdp('Input.dispatchKeyEvent',{type:'keyUp',key,code,windowsVirtualKeyCode:virtual,modifiers});
        for(const[,key,code,v]of held.reverse())await cdp('Input.dispatchKeyEvent',{type:'keyUp',key,code,windowsVirtualKeyCode:v,modifiers:0});
        await rendered();
    }
    async function click(x,y){
        await cdp('Input.dispatchMouseEvent',{type:'mousePressed',x,y,button:'left',clickCount:1});
        await cdp('Input.dispatchMouseEvent',{type:'mouseReleased',x,y,button:'left',clickCount:1});await rendered();
    }
    const raw=path=>evaluate(`FS.readFile(${JSON.stringify(path)},{encoding:'utf8'})`);
    const exists=path=>evaluate(`FS.analyzePath(${JSON.stringify(path)}).exists`);
    const idle=()=>evaluate('!Module.editorUnsaved&&!Module.editorPersistencePending&&!Module.editorInputPending');
    const treeText=node=>[node.type==='text'?node.text:'',...(node.content||[]).map(treeText)].join('');
    const text=async path=>treeText(JSON.parse(await raw(path)));
    const catalog=async()=>JSON.parse(await raw(catalogPath));
    const durable=path=>evaluate(`new Promise((resolve,reject)=>{
        const request=indexedDB.open('/notes');request.onerror=()=>reject(request.error);
        request.onsuccess=()=>{const db=request.result,get=db.transaction('FILE_DATA').objectStore('FILE_DATA').get(${JSON.stringify(path)});
        get.onsuccess=()=>{resolve(get.result?new TextDecoder().decode(get.result.contents):null);db.close();};
        get.onerror=()=>{reject(get.error);db.close();};};})`);
    async function saved(path,expected){
        await until(async()=>await text(path)===expected&&await idle(),`saved ${expected}`);
        assert.equal(await durable(path),await raw(path),'committed note must reach IndexedDB');
    }
    const promptReady=()=>until(()=>evaluate(`document.activeElement.id==='editor-input'&&
        Module.editorInputArea.h*canvas.getBoundingClientRect().height/canvas.height<100&&
        Module.editorInputArea.y*canvas.getBoundingClientRect().height/canvas.height>200`),'text prompt ready');
    async function submit(value){
        await promptReady();await key('a','KeyA',65,2);await cdp('Input.insertText',{text:value});await rendered();await key('Enter','Enter',13);
    }
    async function openSearch(query,path){
        await key('p','KeyP',80,10);await submit(query);await click(250,130);
        await until(()=>evaluate(`document.title.includes(${JSON.stringify(path.split('/').at(-1))})&&document.activeElement.id==='editor-input'`),'search result article and focus');
    }
    const openManager=()=>key('m','KeyM',77,10);
    async function propertiesMatch(expected){
        await until(async()=>{const info=(await catalog()).articles[beta.split('/').at(-1)];return Object.entries(expected).every(([k,v])=>info?.[k]===v)&&await idle();},'persisted article properties');
        assert.equal(await durable(catalogPath),await raw(catalogPath));
    }
    const archives=async(trash,name)=>evaluate(`(()=>{
        const path=${JSON.stringify(recoveryRoot)}+${JSON.stringify(trash?'/trash':'/versions')};
        if(!FS.analyzePath(path).exists)return[];
        return FS.readdir(path).filter(id=>id.endsWith('.json')).map(id=>({id,...JSON.parse(FS.readFile(path+'/'+id,{encoding:'utf8'}))}))
            .filter(record=>!${JSON.stringify(name)}||record.name===${JSON.stringify(name)})
            .sort((a,b)=>b.time-a.time||(a.id<b.id?1:a.id>b.id?-1:0));})()`);
    async function screenshot(name){await rendered();await writeFile(join(build,name),Buffer.from((await cdp('Page.captureScreenshot')).data,'base64'));proof.screenshots.push(name);}
    const pass=name=>{proof.checks.push(name);console.log(`PASS: ${name}`);};

    await cdp('Page.enable');await cdp('Runtime.enable');
    const downloadDir=join(profile,'downloads');await mkdir(downloadDir);
    await cdp('Browser.setDownloadBehavior',{behavior:'allow',downloadPath:downloadDir,eventsEnabled:true});
    await cdp('Emulation.setDeviceMetricsOverride',{width:1100,height:760,deviceScaleFactor:1,mobile:false});
    if(cpuThrottle>1)await cdp('Emulation.setCPUThrottlingRate',{rate:cpuThrottle});
    await cdp('Page.navigate',{url:origin+'/notelab.html'});await cdp('Page.bringToFront');await ready();

    function png(){
        const chunk=(type,data)=>{const t=Buffer.from(type),out=Buffer.alloc(data.length+12);out.writeUInt32BE(data.length);t.copy(out,4);data.copy(out,8);out.writeUInt32BE(crc32(Buffer.concat([t,data])),8+data.length);return out;};
        const header=Buffer.alloc(13);header.writeUInt32BE(240);header.writeUInt32BE(120,4);header[8]=8;header[9]=2;
        const pixels=Buffer.alloc(120*(1+240*3));for(let y=0;y<120;y++)for(let x=0;x<240;x++){const i=y*721+1+x*3;pixels[i]=x<120?40:230;pixels[i+1]=100+y;pixels[i+2]=x<120?210:60;}
        return Buffer.concat([Buffer.from([137,80,78,71,13,10,26,10]),chunk('IHDR',header),chunk('IDAT',deflateSync(pixels)),chunk('IEND',Buffer.alloc(0))]);
    }
    const p=text=>({type:'paragraph',content:text?[{type:'text',text}]:[]});
    const h=(level,text)=>({type:'heading',attrs:{level},content:[{type:'text',text}]});
    const harborTitle='退潮后的港湾',harborPath='/notes/'+harborTitle+'.json';
    const ink=(text,color)=>({type:'paragraph',content:[{type:'text',text,marks:[{type:'textStyle',attrs:{color}}]}]});
    const harbor={type:'doc',attrs:{proof:'publishing-preview'},content:[
        h(1,'退潮后的港湾'),ink('水面有光 Tides','#b40040'),p('潮水退去以后，石阶露出沉积多年的细纹。我们沿着旧岸线，从渔船旁的小路向东走。'),
        h(2,'沿堤步行'),p('风从海面吹过来的时候，码头上还留着清晨的薄雾。抬头望去，白色灯塔正立在湾口。'),
        p('The footpath follows the curve of the old seawall. At low tide it leads all the way to the lighthouse.')
    ]};
    for(const title of ['旧渔网','逆流的船','盐田午后','测绘手记','海湾的回声','湿地','近岸海图','夜航前夕','穿过沙洲','船工访谈','灯火靠岸']){
        harbor.content.push(h(2,title),p('沿着迎风的小径前行。栏杆外的木桩和远处的礁石，一起标出了浅滩的位置。'));
        if(title==='海湾的回声')harbor.content.push(ink('灯塔在海雾里','#76358e'));
        harbor.content.push(p('Field notes · When the wind turns, the edge of the estuary slowly changes shape.'),
            p('到了涨潮时，才知道海面看似安静，底下却一直在缓慢流动。'));
    }
    harbor.content.push(p('归航原句'));
    const originalHarbor=JSON.stringify(harbor);
    const originalAlpha=JSON.stringify({type:'doc',attrs:{untouched:'longform-fixture'},content:[h(1,'Introduction'),p('Opening body'),h(2,'Details'),p('Nested body'),h(1,'Conclusion'),p('Ending body')]});
    const originalBeta=JSON.stringify({type:'doc',content:[
        p(''),{type:'paragraph',content:[{type:'text',text:'Reference link',marks:[{type:'link',attrs:{href:'https://example.invalid/blog-reference'}}]}]},
        h(1,'海岸 <日志>'),p('A field sketch from the inlet.'),h(2,'旧港 & 航线'),p('潮汐日记')
    ]});
    const json=async path=>JSON.parse(await raw(path));
    const allNodes=node=>[node,...(node.content||[]).flatMap(allNodes)];
    async function persistWhere(path,predicate,label){await until(async()=>predicate(await json(path))&&await idle(),label);assert.equal(await durable(path),await raw(path));}
    const tidalTitle='沿海潮汐手记',tidalPath='/notes/'+tidalTitle+'.json';
    const chapters=[
        ['出发前的地图','沿海测绘','罗盘和便笺'],['河口的早晨','石阶水位','迎风的芦苇'],
        ['走近盐田','方格里的海','晒盐人的木尺'],['浅滩来信','白鹭的脚印','旧码头的潮声'],
        ['雨落南湾','雨水和海水','薄暮中的船灯'],['海堤以北','防风林小路','潮沟边的标记'],
        ['远岸的灯塔','借光辨认岸线','透镜下的灰尘'],['石桥的下午','桥下的旧航线','晚潮刻度'],
        ['返航日志','向海风告别','回到灯下']
    ];
    const tidal={type:'doc',content:[]};
    for(const [chapter,section,detail] of chapters){
        tidal.content.push(h(1,chapter),p('从堤岸出发，沿着旧水道慢慢向东。'),h(2,section),
            p('云影从木桩边移过。涨水时水面宽阔，退潮后能看见沙里的石纹。'),h(3,detail));
        const reading=p(detail==='晚潮刻度'?'以水为尺，记录旧渡口石阶上的潮痕。':'停船的一刻，风吹开了手中的纸页。');
        if(detail==='晚潮刻度')reading.content[0].marks=[{type:'textStyle',attrs:{color:'#b40040'}}];
        if(detail==='晚潮刻度')tidal.content.push(p('大风过去，风向仪仍指着漆黑的海湾。'));
        tidal.content.push(reading,p('Field notes · The oldest tide mark is still visible at low water.'));
    }
    for(let i=0;i<10;i++)tidal.content.push(p('归档附记 '+(i+1)+' · 对照各日的航海日志，核实潮位表中每处水线的高度。'));
    tidal.content.push(p('归档原句'));
    const originalTidal=JSON.stringify(tidal);
    await evaluate(`new Promise((r,j)=>{
        FS.writeFile(${JSON.stringify(alpha)},${JSON.stringify(originalAlpha)});FS.writeFile(${JSON.stringify(beta)},${JSON.stringify(originalBeta)});
        FS.writeFile(${JSON.stringify(tidalPath)},${JSON.stringify(originalTidal)});
        FS.writeFile(${JSON.stringify(harborPath)},${JSON.stringify(originalHarbor)});FS.syncfs(false,e=>e?j(e):r());})`);
    async function switchDraft(title){
        await key('p','KeyP',80,2);await cdp('Input.insertText',{text:title});await rendered();await key('Enter','Enter',13);
        await until(()=>evaluate(`document.title===${JSON.stringify(title+'.json — Note Lab')}&&document.activeElement.id==='editor-input'`),'opened '+title);
    }
    async function outlinePixels(){
        await rendered();const {data}=await cdp('Page.captureScreenshot');
        return evaluate(`(async()=>{
            const image=await createImageBitmap(await (await fetch('data:image/png;base64,'+${JSON.stringify(data)})).blob());
            const ctx=new OffscreenCanvas(image.width,image.height).getContext('2d');ctx.drawImage(image,0,0);image.close();
            const {data:rgb,width,height}=ctx.getImageData(0,0,ctx.canvas.width,ctx.canvas.height);
            const d=width/canvas.clientWidth,bar=canvas.clientWidth<700?98:52;
            let first=-1,last=-1,leftInkRows=0,railFirst=-1,railLast=-1,focusFirst=-1,focusLast=-1;
            for(let y=0;y<height;y++){
                for(let x=0;x<width;x++){
                    const i=(y*width+x)*4;
                    if(rgb[i]>130 && rgb[i+1]<70 && rgb[i+2]<130 && rgb[i]-rgb[i+1]>100){
                        if(first<0)first=y;last=y;if(x<220*d)leftInkRows++;break;
                    }
                }
                const i=(y*width+Math.floor(7*d))*4;
                if(y>=(bar+44)*d && Math.abs(rgb[i]-67)<3 && Math.abs(rgb[i+1]-124)<3 && Math.abs(rgb[i+2]-98)<3){
                    if(railFirst<0)railFirst=y;railLast=y;
                }
                const j=(y*width+Math.floor(5*d))*4;
                if(y>=(bar+44)*d && Math.abs(rgb[j]-130)<3 && Math.abs(rgb[j+1]-160)<3 && Math.abs(rgb[j+2]-142)<3){
                    if(focusFirst<0)focusFirst=y;focusLast=y;
                }
            }
            return {line:first<0?null:(first+last)/(2*d),leftInkRows,rail:railFirst<0?null:(railFirst+railLast)/(2*d),
                candidate:focusFirst<0?null:(focusFirst+focusLast)/(2*d)};
        })()`);
    }
    const outlineButton=()=>evaluate('canvas.clientWidth<360?8+(canvas.clientWidth-16)/4*1.5:canvas.clientWidth-220');
    async function wheelBody(delta){
        const x=await evaluate('canvas.clientWidth-35');await cdp('Input.dispatchMouseEvent',{type:'mouseWheel',x,y:320,deltaX:0,deltaY:delta});await rendered();
    }
    async function readTideMark(){
        await key('End','End',35,2);for(let i=0;i<4;i++)await key('ArrowLeft','ArrowLeft',37,8);
        const top=await evaluate('Module.editorInputArea.y*canvas.clientHeight/canvas.height');
        let line=(await outlinePixels()).line;
        // Place the reference paragraph near the top within the same
        // subsection, leaving the selected final paragraph offscreen.
        for(let i=0;i<60 && (line===null || line<top+120);i++){await wheelBody(-200);line=(await outlinePixels()).line;}
        assert.ok(line!==null && line>=top+120,'colored reading landmark is reachable from the final selection');
        for(let i=0;i<40 && line>top+60;i++){await wheelBody(50);line=(await outlinePixels()).line;}
        assert.ok(line!==null && line>=top && line<=top+60,`the colored paragraph is near the top of the reading viewport (line ${line}, top ${top})`);
        return line;
    }
    await reload();await until(()=>evaluate('document.title.includes("000 Outline.json")'),'outline fixture article');
    await switchDraft(tidalTitle);
    const writerActive=()=>evaluate("document.activeElement.id==='editor-input'");
    const canvasHasKeyboard=()=>evaluate('document.activeElement===canvas');
    const outlineKey=()=>key('o','KeyO',79,10);
    const readingBefore=await readTideMark(),wideBox=await evaluate('Module.editorInputArea');
    await outlineKey();
    const readingOpen=await outlinePixels();
    assert.ok(await canvasHasKeyboard(),'keyboard ownership moves to the outline');
    assert.deepEqual(await evaluate('Module.editorInputArea'),wideBox);
    assert.ok(readingOpen.line!==null && Math.abs(readingOpen.line-readingBefore)<=1,'opening the outline preserves manual reading position');
    assert.ok(readingOpen.rail>96 && readingOpen.rail<730,'section 24 is scrolled into the visible outline');
    await screenshot('browser-longform-reading-outline.png');
    await wheelBody(-400);const above=await outlinePixels();
    assert.ok(above.rail!==null && Math.abs(above.rail-readingOpen.rail)>40,'active outline section follows scrolling the manuscript independently of the caret');
    await wheelBody(400);
    const returned=await outlinePixels();
    assert.ok(Math.abs(returned.rail-readingOpen.rail)<=1 && Math.abs(returned.line-readingBefore)<=1,'scrolling back restores the highlighted subsection and visible manuscript line');
    await key('Escape','Escape',27);assert.ok(await writerActive());
    assert.equal((await outlinePixels()).rail,readingOpen.rail,'desktop Escape leaves the outline pinned');
    await wheelBody(-20000);const firstSection=await outlinePixels();
    assert.ok(firstSection.rail>=113 && firstSection.rail<=122,
        `scrolling to the beginning reveals the first heading in the pinned outline (rail ${firstSection.rail})`);
    await cdp('Input.insertText',{text:'已校对'});await persistWhere(tidalPath,doc=>treeText(doc.content.at(-1))==='已校对','Escape returns to the original offscreen selection');
    await key('z','KeyZ',90,2);await persistWhere(tidalPath,doc=>treeText(doc.content.at(-1))==='归档原句','one undo restores last paragraph');
    pass('Opening the desktop outline preserves the offscreen selection and reading line, reveals its deep heading, and follows manuscript scrolling');

    // Close the pinned outline, return to the reference paragraph and open it
    // again. Left selects the visible parent, then folds its children.
    await outlineKey();const foldReading=await readTideMark();await outlineKey();
    const atChild=await outlinePixels();
    await key('ArrowLeft','ArrowLeft',37);const parentSelected=await outlinePixels();
    assert.equal(parentSelected.rail,atChild.rail,'keyboard selection alone leaves the reading indicator on its child');
    await key('ArrowLeft','ArrowLeft',37);const folded=await outlinePixels();
    assert.ok(folded.rail!==null && folded.rail<atChild.rail-30,'folding marks the parent of the current reading subsection');
    assert.ok(Math.abs(folded.line-foldReading)<=1);
    await screenshot('browser-longform-reading-folded.png');
    await key('ArrowRight','ArrowRight',39);const expanded=await outlinePixels();
    assert.ok(expanded.candidate<expanded.rail-30,'Right opens the candidate parent while keeping its child active');
    await key('ArrowRight','ArrowRight',39);const childCandidate=await outlinePixels();
    assert.ok(Math.abs(childCandidate.candidate-childCandidate.rail)<2,'Right moves the candidate to its first child');
    await key('ArrowUp','ArrowUp',38);await key('ArrowDown','ArrowDown',40);
    assert.equal((await outlinePixels()).candidate,childCandidate.candidate,'Up and Down return to the same candidate without moving the caret');
    await key('ArrowLeft','ArrowLeft',37);await key('ArrowLeft','ArrowLeft',37);
    await key('Enter','Enter',13);assert.ok(await writerActive());
    await cdp('Input.insertText',{text:'校订 · '});
    await persistWhere(tidalPath,doc=>doc.content.some(n=>n.type==='heading'&&treeText(n)==='校订 · 桥下的旧航线'),'Enter opens the folded parent heading');
    await key('z','KeyZ',90,2);await persistWhere(tidalPath,doc=>treeText(doc)===treeText(tidal),'undo outline jump edit');
    pass('Outline keyboard selection is distinct from the reading section, folding highlights its parent, and Enter returns editing to that heading');

    // Reload in a compact viewport, which starts in the manuscript regardless
    // of the previous desktop sidebar state.
    await cdp('Emulation.setDeviceMetricsOverride',{width:390,height:700,deviceScaleFactor:2,mobile:true});
    await cdp('Emulation.setTouchEmulationEnabled',{enabled:true,maxTouchPoints:2});
    await reload();const phoneBefore=await readTideMark();
    async function tap(x,y){
        await cdp('Input.dispatchTouchEvent',{type:'touchStart',touchPoints:[{x,y,id:1,radiusX:2,radiusY:2,force:1}]});
        await cdp('Input.dispatchTouchEvent',{type:'touchEnd',touchPoints:[]});await rendered();
    }
    const phoneButton=await outlineButton();await tap(phoneButton,24);
    const drawer=await outlinePixels();
    assert.ok(drawer.rail!==null && drawer.line!==null && Math.abs(drawer.line-phoneBefore)<2,'phone drawer highlights the current section over unchanged text');
    await screenshot('browser-longform-outline-phone.png');
    await tap(phoneButton,24);
    const phoneClosed=await outlinePixels();
    assert.ok(await writerActive() && phoneClosed.rail===null && phoneClosed.line!==null && Math.abs(phoneClosed.line-phoneBefore)<2,
        'second tap returns to the same phone manuscript and reading line');
    await tap(phoneButton,24);await tap(365,320);
    assert.ok(await writerActive(),'tapping exposed manuscript dismisses the drawer and restores its input');
    await cdp('Input.insertText',{text:'已校对'});await persistWhere(tidalPath,doc=>treeText(doc.content.at(-1))==='已校对',
        'outside dismissal retains the original selection instead of placing a caret at the tap');
    await key('z','KeyZ',90,2);await persistWhere(tidalPath,doc=>treeText(doc.content.at(-1))==='归档原句','undo outside-dismissal edit');
    await readTideMark();await tap(phoneButton,24);await tap(110,(await outlinePixels()).rail);
    assert.ok(await writerActive(),'touching a heading returns input to the manuscript');
    await cdp('Input.insertText',{text:'新 · '});
    await persistWhere(tidalPath,doc=>doc.content.some(n=>n.type==='heading'&&treeText(n)==='新 · 晚潮刻度'),'touch opens the actual current H3 section');
    await key('z','KeyZ',90,2);await persistWhere(tidalPath,doc=>treeText(doc)===treeText(tidal),'undo phone heading edit');
    pass('The narrow touch drawer closes to the manuscript at the same reading line and tapping the visible current row opens the correct deep heading');

    await tap(84,22);const focusBox=await evaluate('Module.editorInputArea');
    await tap(48,22);await tap(100,155);assert.ok(await canvasHasKeyboard());
    assert.notEqual((await outlinePixels()).rail,null,'third Writing Options item opens the actual outline by touch');
    assert.deepEqual(await evaluate('Module.editorInputArea'),focusBox,'transient outline overlays the focused writing column');
    await screenshot('browser-longform-outline-focus-writing.png');await key('Escape','Escape',27);
    assert.ok(await writerActive());assert.deepEqual(await evaluate('Module.editorInputArea'),focusBox,'Esc from Outline remains in focus writing');
    await key('Escape','Escape',27);
    assert.notDeepEqual(await evaluate('Module.editorInputArea'),focusBox,'a second Escape exits focus writing');
    proof.outlineReading={desktop:readingBefore,desktopOpened:readingOpen.line,phone:phoneBefore,phoneOpened:drawer.line,phoneClosed:phoneClosed.line,
        activeRow:atChild.rail,foldedRow:folded.rail,firstRow:firstSection.rail};
    pass('Writing Options opens the focus outline by touch, and Escape dismisses it while keeping the focused writing column');

    await cdp('Emulation.setDeviceMetricsOverride',{width:840,height:670,deviceScaleFactor:1,mobile:false});
    await cdp('Emulation.setTouchEmulationEnabled',{enabled:false});
    await reload();await click(45,24);
    const fullColumn=await evaluate('Module.editorInputArea');
    assert.equal(fullColumn.w,760,'manuscript starts with the desktop article sidebar hidden');
    const fullLine=await readTideMark(),reflows=[];
    for(let i=0;i<3;i++){
        await outlineKey();
        const narrowColumn=await evaluate('Module.editorInputArea'),narrowLine=(await outlinePixels()).line;
        assert.ok(narrowColumn.w<fullColumn.w-180 && narrowLine!==null && Math.abs(narrowLine-fullLine)<2,
            `opening rewraps the manuscript around the reading line (before ${fullLine}, after ${narrowLine})`);
        await outlineKey();assert.deepEqual(await evaluate('Module.editorInputArea'),fullColumn);
        const closedLine=(await outlinePixels()).line;
        assert.ok(closedLine!==null && Math.abs(closedLine-fullLine)<2,'restoring the full column keeps the original line position');
        reflows.push({width:narrowColumn.w,opened:narrowLine,closed:closedLine});
    }
    proof.outlineReading.fullWidth=fullColumn.w;proof.outlineReading.reflow=reflows;
    await outlineKey();await key('Escape','Escape',27);assert.ok(await writerActive());
    await cdp('Emulation.setDeviceMetricsOverride',{width:390,height:700,deviceScaleFactor:1,mobile:true});
    await until(()=>evaluate('canvas.width===390 && canvas.height===700'),'docked outline resizes to phone');
    const resized=await outlinePixels();
    assert.ok(await writerActive() && resized.rail===null && resized.leftInkRows>6,
        'shrinking a docked outline while editing exposes the manuscript, including the left side under the old drawer');
    pass('Real reflow preserves the reading line across three desktop outline toggles, and resizing to a phone leaves the active manuscript exposed');

    function previewPane(w){return w>=1000?(w+240)/2:0;}
    async function dropOnPublication(x,y){
        const result=await evaluate(`(()=>{
            const dir='/notes/.notelab-writing/assets',assets=()=>FS.analyzePath(dir).exists?FS.readdir(dir).sort():[];
            const transfer=new DataTransfer(),name='reader-drop.png';
            transfer.items.add(new File([new Uint8Array(${JSON.stringify(Array.from(png()))})],name,{type:'image/png'}));
            const event=new DragEvent('drop',{clientX:${x},clientY:${y},bubbles:true,cancelable:true,dataTransfer:transfer});
            const before=assets(),read=Blob.prototype.arrayBuffer;let reads=0;
            Blob.prototype.arrayBuffer=function(){if(this.name===name)reads++;return read.call(this);};
            try{Module.canvas.dispatchEvent(event);}finally{Blob.prototype.arrayBuffer=read;}
            return {consumed:event.defaultPrevented,reads,before,after:assets()};
        })()`);
        assert.ok(result.consumed,'dropping a supported PNG on a published page suppresses browser file navigation');
        assert.equal(result.reads,0,'the publication consumes the drop before importing the file');
        assert.deepEqual(result.after,result.before,'the drop creates no workspace asset');
        await rendered();
    }
    async function previewMarks(){
        await rendered();const {data}=await cdp('Page.captureScreenshot');
        return evaluate(`(async()=>{
            const image=await createImageBitmap(await (await fetch('data:image/png;base64,'+${JSON.stringify(data)})).blob());
            const ctx=new OffscreenCanvas(image.width,image.height).getContext('2d');ctx.drawImage(image,0,0);image.close();
            const {data:rgba,width,height}=ctx.getImageData(0,0,ctx.canvas.width,ctx.canvas.height);
            const w=canvas.clientWidth,d=width/w,left=Math.ceil((w>=1000?(w+240)/2:0)*d),top=(w<700?98:52)*d;
            const boxes={red:null,violet:null};
            for(let y=top;y<height-40*d;y++)for(let x=left;x<width;x++){
                const i=(y*width+x)*4,r=rgba[i],g=rgba[i+1],b=rgba[i+2];
                const key=r>120 && r-g>100 && b<125?'red':r>85 && r<165 && g<105 && b>110 && b-g>62 && b-r>10?'violet':null;
                if(!key)continue;
                const box=boxes[key]||(boxes[key]={left:x,right:x,top:y,bottom:y,pixels:0});
                box.left=Math.min(box.left,x);box.right=Math.max(box.right,x);
                box.top=Math.min(box.top,y);box.bottom=y;box.pixels++;
            }
            for(const box of Object.values(boxes))if(box){
                box.width=(box.right-box.left+1)/d;box.height=(box.bottom-box.top+1)/d;
                box.x=box.left/d;box.y=(box.top+box.bottom)/(2*d);
            }
            return boxes;
        })()`);
    }
    function previewTargets(w,focus=false){
        const left=focus?0:previewPane(w),pane=w-left,bar=focus?44:w<700?98:52,stack=pane<540;
        const presetWidth=Math.min(82,(pane-16-(stack?100:158))/2);
        const first=left+(pane>=540?108:8),presetY=bar+(stack?44:0);
        return {
            desktop:[first+presetWidth/2,presetY+22],mobile:[first+presetWidth*1.5,presetY+22],
            save:[w-8-(stack?0:58)-47,presetY+42],close:[w-8-26,bar+42],
            pageTop:bar+(stack?96:52)+6
        };
    }
    const previewResults=[];
    for(const [w,height,dpr] of [[320,568,2],[390,844,2],[1100,760,1],[1800,860,1]]){
        const handset=w<700,press=handset?tap:click,controls=previewTargets(w);
        await cdp('Emulation.setDeviceMetricsOverride',{width:w,height,deviceScaleFactor:dpr,mobile:handset});
        await cdp('Emulation.setTouchEmulationEnabled',{enabled:handset,maxTouchPoints:2});
        await reload();await switchDraft(harborTitle);
        if(w===320){
            await key('End','End',35,2);for(let i=0;i<4;i++)await key('ArrowLeft','ArrowLeft',37,8);
        }
        const sourceBefore=await raw(harborPath);
        const openPreview=()=>browserTools(evaluate,press)('preview');
        await openPreview();
        const automatic=(await previewMarks()).red;
        assert.ok(automatic && automatic.pixels>100,'mixed-script publication text is painted');
        assert.ok(await canvasHasKeyboard(),'publication owns keyboard input');
        await screenshot('browser-longform-preview-'+w+'.png');
        await press(...controls.mobile);const mobile=(await previewMarks()).red;
        await press(...controls.desktop);const desktop=(await previewMarks()).red;
        assert.ok(mobile && desktop);
        assert.deepEqual(automatic,w<1800?mobile:desktop,'automatic preset uses the actual available publishing pane');
        assert.ok(mobile.x!==desktop.x && (w===1800 || mobile.height>desktop.height*1.5),'desktop and phone choices draw distinct real pages');
        previewResults.push({w,automatic,mobile,desktop});
        if(w===320){
            // The bottom two points of each 44-point control accept genuine taps.
            await press(...controls.save);
            const exported=await until(async()=>{
                try{return (await readFile(join(downloadDir,harborTitle+'.html'),'utf8'))||null;}catch{return null;}
            },'HTML download from the bottom edge of the 320-point preview action');
            assert.ok(exported.includes('<!doctype html>') || exported.includes('<!DOCTYPE html>'));
            assert.ok(exported.includes('水面有光 Tides') && exported.includes('灯塔在海雾里'));
            await dropOnPublication(165,300);assert.ok(await canvasHasKeyboard());
            await key('Backspace','Backspace',8);await key('b','KeyB',66,2);
            await cdp('Input.insertText',{text:'只读'});await rendered();
            assert.ok(await idle(),'backspace, formatting and direct text in the reader leave the draft clean');
            assert.equal(await raw(harborPath),sourceBefore);assert.equal(await durable(harborPath),sourceBefore);
            await tap(...controls.close);assert.ok(await writerActive(),'touching Close returns input to the manuscript');
            await openPreview();assert.deepEqual((await previewMarks()).red,desktop,'explicit desktop choice survives closing and reopening on a phone');
            await tap(...controls.close);await cdp('Input.insertText',{text:'校订归档'});
            await persistWhere(harborPath,doc=>treeText(doc.content.at(-1))==='校订归档','closing publication restores the original four-character selection');
            await key('z','KeyZ',90,2);await persistWhere(harborPath,doc=>treeText(doc)===treeText(harbor),'restore the isolated harbor fixture');
            await openPreview();await tap(...controls.mobile);
            await cdp('Emulation.setDeviceMetricsOverride',{width:320,height:220,deviceScaleFactor:2,mobile:true});
            await key('Home','Home',36);
            const shortMark=(await previewMarks()).red;
            assert.ok(shortMark && shortMark.height>=14,'a complete text line remains readable in the short fullscreen publication');
            await screenshot('browser-longform-preview-short.png');
            await tap(286,42);assert.ok(await writerActive(),'the short publication retains the full Close hit target');
            pass('The 320-point preview starts legibly, exports real HTML from a touch target, remembers the explicit preset and restores the selected manuscript text');
        }else if(w===390){
            await tap(...controls.mobile);
            async function swipePreview(distance){
                const touchPoint=y=>({x:200,y,id:1,radiusX:2,radiusY:2,force:1}),start=680;
                await cdp('Input.dispatchTouchEvent',{type:'touchStart',touchPoints:[touchPoint(start)]});
                const steps=Math.ceil(distance/70);
                for(let i=1;i<=steps;i++){
                    await cdp('Input.dispatchTouchEvent',{type:'touchMove',touchPoints:[touchPoint(start-distance*i/steps)]});await rendered();
                }
                await cdp('Input.dispatchTouchEvent',{type:'touchEnd',touchPoints:[]});await rendered();
            }
            await swipePreview(420);
            assert.equal((await previewMarks()).red,null,'touch swiping moves the actual publication past the opening paragraph');
            let mark=(await previewMarks()).violet;
            for(let i=0;i<24 && !mark;i++){await swipePreview(250);mark=(await previewMarks()).violet;}
            assert.ok(mark,'violet reading landmark reached well past the beginning');
            for(let i=0;i<32 && mark && mark.y>controls.pageTop+48;i++){await swipePreview(24);mark=(await previewMarks()).violet;}
            assert.ok(mark && mark.y>=controls.pageTop && mark.y<=controls.pageTop+48,'manually read publication landmark is near the page top');
            await screenshot('browser-longform-preview-reading-mobile.png');await tap(...controls.desktop);
            const switched=await previewMarks();
            assert.ok(switched.violet && !switched.red && Math.abs(switched.violet.y-mark.y)<20,'the alternate preset opens the same passage within one line');
            await screenshot('browser-longform-preview-reading-desktop.png');await tap(...controls.mobile);
            const back=(await previewMarks()).violet;
            assert.ok(back && Math.abs(back.y-mark.y)<3,'returning to the original preset retains the visible reading line');
            await key('Home','Home',36);assert.deepEqual((await previewMarks()).red,mobile,'preview keyboard Home scrolls to beginning');
            await key('PageDown','PageDown',34);assert.equal((await previewMarks()).red,null);
            await key('Escape','Escape',27);assert.ok(await writerActive());
            assert.equal(await raw(harborPath),sourceBefore);assert.equal(await durable(harborPath),sourceBefore);
            proof.previewAnchor={mobile:mark.y,desktop:switched.violet.y,back:back.y};
            pass('Switching publishing presets retains a scrolled passage, and Home, Page Down and Escape operate on the read-only preview');

            await tap(84,22);const focused=await evaluate('Module.editorInputArea');
            await key('t','KeyT',84,10);await tap(335,72);await tap(103,120);
            assert.ok((await previewMarks()).red && await canvasHasKeyboard(),'publishing preview opens from focused writing');
            await tap(...previewTargets(w,true).close);
            assert.deepEqual(await evaluate('Module.editorInputArea'),focused);assert.ok(await writerActive());
            await key('Escape','Escape',27);assert.notDeepEqual(await evaluate('Module.editorInputArea'),focused);
            pass('Publishing preview opened from focused writing returns to the same focused writing column and caret');
        }else{
            await key('Escape','Escape',27);assert.ok(await writerActive());
            assert.equal(await raw(harborPath),sourceBefore);
            if(w===1800){
                await key('e','KeyE',69,10);assert.ok(await canvasHasKeyboard(),'publishing shortcut opens the reader');
                await key('Tab','Tab',9);await key('Tab','Tab',9);await key('Enter','Enter',13);
                assert.deepEqual((await previewMarks()).red,mobile,'Tab and Enter activate the phone preset');
                let landmark=null;
                for(let page=0;page<20 && !landmark;page++){
                    await key('PageDown','PageDown',34);landmark=(await previewMarks()).violet;
                }
                assert.ok(landmark,'reached the live split reading landmark');
                await click(435,260);assert.ok(await writerActive(),'clicking the split manuscript returns editor input');
                await dropOnPublication(1500,300);assert.ok(await writerActive());
                assert.equal(await raw(harborPath),sourceBefore);
                await cdp('Input.insertText',{text:'并排校对'});
                await persistWhere(harborPath,doc=>treeText(doc).includes('并排校对'),'editing the split manuscript updates its article');
                const edited=(await previewMarks()).violet;
                assert.ok(edited && Math.abs(edited.y-landmark.y)<20,'updating the split manuscript preserves the publication passage');
                await key('z','KeyZ',90,2);await persistWhere(harborPath,doc=>treeText(doc)===treeText(harbor),'undo split manuscript edit');
                const undone=(await previewMarks()).violet;
                assert.ok(undone && Math.abs(undone.y-landmark.y)<3,'undo retains the original reading line');
                proof.livePreviewAnchor={before:landmark.y,edit:edited.y,undo:undone.y};
                await key('e','KeyE',69,10);assert.ok(await writerActive());
                pass('The direct publishing shortcut opens the reader, Tab and Enter operate its controls and clicking the split manuscript resumes writing');
            }
        }
    }
    proof.previewPresets=previewResults;
    pass('Automatic preview uses the phone page in a 430-point desktop split and the desktop page in a 780-point split');
    await cdp('Emulation.setDeviceMetricsOverride',{width:1100,height:760,deviceScaleFactor:1,mobile:false});
    await reload();await switchDraft('000 Outline');
    console.log('STAGE: outline folding and section drag');
    // The outline starts below the single-row desktop toolbar.
    const outlineRow=44,firstHeadingY=52+44+outlineRow/2;
    await key('o','KeyO',79,10);await click(22,firstHeadingY);assert.equal(await raw(alpha),originalAlpha,'fold is presentation only');
    await click(90,firstHeadingY+outlineRow);await cdp('Input.insertText',{text:'Jump '});
    await persistWhere(alpha,doc=>treeText(doc.content[4])==='Jump Conclusion','folded outline jump targets next visible heading');
    await key('z','KeyZ',90,2);await persistWhere(alpha,doc=>treeText(doc.content[4])==='Conclusion','undo heading insertion');
    await cdp('Input.dispatchMouseEvent',{type:'mousePressed',x:222,y:firstHeadingY,button:'left',clickCount:1});
    for(const y of [firstHeadingY+20,firstHeadingY+outlineRow,firstHeadingY+outlineRow+14])await cdp('Input.dispatchMouseEvent',{type:'mouseMoved',x:222,y,buttons:1});
    await cdp('Input.dispatchMouseEvent',{type:'mouseReleased',x:222,y:firstHeadingY+outlineRow+14,button:'left',clickCount:1});await rendered();
    await persistWhere(alpha,doc=>treeText(doc.content[0])==='Conclusion'&&treeText(doc.content[2])==='Introduction'&&treeText(doc.content[4])==='Details','whole-section outline drag preserves nested body');
    await screenshot('browser-longform-outline-validation.png');await click(400,180);await key('z','KeyZ',90,2);
    await persistWhere(alpha,doc=>treeText(doc.content[0])==='Introduction','section movement single undo');
    pass('Folded outline navigation and drag reorder use actual pointer events, move complete nested sections, preserve metadata and undo');
    await key('o','KeyO',79,10);await click(95,204);await until(()=>evaluate('document.title.includes("001 Images.json")'),'image fixture selected');
    const input=async text=>{await cdp('Input.insertText',{text});await rendered();};
    await input('-');await input(' ');await input('First item');await key('Enter','Enter',13);await input('Second item');await key('Enter','Enter',13);await key('Enter','Enter',13);
    await input('```js');await key('Enter','Enter',13);await input('console.log("<hello>");');await key('Enter','Enter',13);await input('```');await key('Enter','Enter',13);
    await persistWhere(beta,doc=>allNodes(doc).some(n=>n.type==='bulletList')&&allNodes(doc).some(n=>n.type==='codeBlock'&&treeText(n).includes('console.log')),'Markdown lists and fenced code');
    pass('Typed Markdown list continuation/empty-item exit and fenced code survive browser input and save');
    const chooseTool=browserTools(evaluate,click);
    const image=png(),imagePath=join(profile,'fixture.png');await writeFile(imagePath,image);
    await cdp('Page.setInterceptFileChooserDialog',{enabled:true});
    async function chooseFile(path){
        await until(()=>evaluate('!!document.querySelector("input[data-editor-import]")'),'production import input');
        const root=(await cdp('DOM.getDocument')).root.nodeId;
        const nodeId=(await cdp('DOM.querySelector',{nodeId:root,selector:'input[data-editor-import]'})).nodeId;
        await cdp('DOM.setFileInputFiles',{nodeId,files:[path]});await rendered();
    }
    console.log('STAGE: image file picker');
    await chooseTool('image');await chooseFile(imagePath);
    await persistWhere(beta,doc=>allNodes(doc).filter(n=>n.type==='image').length===1,'file-picker image insertion');
    let images=allNodes(await json(beta)).filter(n=>n.type==='image'),src=images[0].attrs.src;
    const asset='/notes/.notelab-writing/assets/'+src.slice('notelab-asset:'.length);
    assert.deepEqual(Buffer.from(await evaluate(`Array.from(FS.readFile(${JSON.stringify(asset)}))`)),image);
    // Image insertion leaves the caret at the atom's end, suitable for properties.
    await chooseTool('imageAlt');await submit('Illustration <alt>');await chooseTool('imageCaption');await submit('A local image');await chooseTool('imageWidth');await submit('320');
    await persistWhere(beta,doc=>allNodes(doc).some(n=>n.type==='image'&&n.attrs.alt==='Illustration <alt>'&&n.attrs.caption==='A local image'&&n.attrs.width===320),'image properties persisted');
    await screenshot('browser-longform-image-validation.png');
    const paste=()=>evaluate(`(()=>{const bytes=new Uint8Array(${JSON.stringify(Array.from(image))});const transfer=new DataTransfer();transfer.items.add(new File([bytes],'pasted.png',{type:'image/png'}));document.getElementById('editor-input').dispatchEvent(new ClipboardEvent('paste',{bubbles:true,cancelable:true,clipboardData:transfer}));return true;})()`);
    await paste();await persistWhere(beta,doc=>allNodes(doc).filter(n=>n.type==='image').length===2,'DOM clipboard image paste');
    await evaluate(`(()=>{const transfer=new DataTransfer();transfer.items.add(new File([new Uint8Array(${JSON.stringify(Array.from(image))})],'dropped.png',{type:'image/png'}));Module.canvas.dispatchEvent(new DragEvent('drop',{bubbles:true,cancelable:true,dataTransfer:transfer}));return true;})()`);
    await persistWhere(beta,doc=>allNodes(doc).filter(n=>n.type==='image').length===3,'DOM file drop image insertion');
    assert.equal(await evaluate("FS.readdir('/notes/.notelab-writing/assets').filter(n=>n.endsWith('.png')).length"),1,'identical image imports deduplicate');
    pass('PNG picker, DOM image paste and file drop import actual binary resources; alt/caption/width persist and assets deduplicate');
    async function captureDownloads(){await evaluate(`(()=>{window.imageDownloads=[];const original=URL.createObjectURL;URL.createObjectURL=function(blob){if(blob instanceof Blob)window.imageDownloads.push(blob.arrayBuffer().then(b=>Array.from(new Uint8Array(b))));return original.call(this,blob);};})()`);}
    async function download(){return until(()=>evaluate('window.imageDownloads.length?window.imageDownloads.shift():null'),'downloaded production ZIP bytes');}
    console.log('STAGE: blog export and preview');
    await captureDownloads();await chooseTool('html');const articleBytes=await download();const articleZip=unzip(articleBytes);
    await until(async()=>{try{return (await readFile(join(downloadDir,'001 Images.zip'))).equals(Buffer.from(articleBytes));}catch{return false;}},'actual ZIP file download completion');
    assert.ok(articleZip.has('article.html'));assert.ok(articleZip.get('article.html').toString().includes('&lt;alt&gt;'));
    const articleAsset=[...articleZip].find(([name])=>name.startsWith('assets/'));assert.deepEqual(articleAsset[1],image);assert.equal(articleZip.size,2);
    pass('Actual browser HTML export downloads a ZIP with complete relative image resources and escaped metadata');
    const beforePreview=await raw(beta);await chooseTool('preview');const publishing=previewTargets(1100);
    await click(...publishing.desktop);await screenshot('browser-longform-preview-desktop-validation.png');
    await click(...publishing.mobile);await screenshot('browser-longform-preview-mobile-validation.png');assert.equal(await raw(beta),beforePreview);
    await click(...publishing.close);await key('m','KeyM',77,10);await click(200,290);await click(200,102);await click(270,35);
    await screenshot('browser-longform-history-diff-validation.png');assert.equal(await raw(beta),beforePreview);await key('Escape','Escape',27);
    pass('Desktop/mobile blog preview and history comparison are read-only and render without JavaScript errors');
    console.log('STAGE: workspace backup and restore');
    const synopsis='给编辑的配图说明';
    await chooseTool('synopsis');await submit(synopsis);await propertiesMatch({synopsis});
    await key('m','KeyM',77,10);await click(650,110);await submit('longform,images');
    await click(200,230);await promptReady();await key('ArrowDown','ArrowDown',40);await submit('200');
    await propertiesMatch({tags:'longform,images',synopsis,goal:200,goalUnit:'words'});
    const beforeCatalog=await raw(catalogPath);await click(650,470);const backupBytes=await download();const backupZip=unzip(backupBytes);
    assert.ok(backupZip.has('workspace/001 Images.json'));assert.equal(backupZip.get('workspace/.notelab-writing/catalog.json').toString(),beforeCatalog);assert.deepEqual(backupZip.get('workspace/.notelab-writing/assets/'+src.slice(14)),image);
    assert.ok([...backupZip.keys()].some(k=>k.startsWith('workspace/.notelab-writing/versions/')));
    assert.ok(!backupZip.has('workspace/.notelab-recovery/positions.json'),'workspace backup excludes this device’s reading positions');
    const backupPath=join(downloadDir,'NoteLab-workspace.zip');
    await until(async()=>(await readFile(backupPath)).equals(Buffer.from(backupBytes)),'workspace ZIP finished downloading');
    // The backup Blob can arrive before SDL has retired its export job. Restore
    // stays disabled until then, so wait for the actual file chooser to open.
    await until(async()=>{
        if(await evaluate('!!document.querySelector("input[data-editor-import]")'))return true;
        await click(200,530);
        return evaluate('!!document.querySelector("input[data-editor-import]")');
    },'restore chooser after workspace backup');
    await chooseFile(backupPath);
    await until(async()=>await exists('/notes/.notelab-recovery/active.txt')&&await idle(),'restored workspace selection durably committed');
    const relative=await raw('/notes/.notelab-recovery/active.txt'),restoredRoot='/notes/'+relative;
    assert.ok(relative.startsWith('.notelab-restored/'));const restoredNote=restoredRoot+'/001 Images.json';
    assert.equal(await raw(restoredNote),beforePreview);assert.equal(await raw(restoredRoot+'/.notelab-writing/catalog.json'),beforeCatalog);assert.equal(await raw(beta),beforePreview,'original workspace preserved');
    assert.deepEqual(Buffer.from(await evaluate(`Array.from(FS.readFile(${JSON.stringify(restoredRoot+'/.notelab-writing/assets/'+src.slice(14))}))`)),image);
    await reload();
    assert.equal(await raw('/notes/.notelab-recovery/active.txt'),relative);assert.equal(await raw(restoredNote),beforePreview);
    // Reopened app must edit the restored workspace, not merely retain copied files.
    await click(95,204);await until(()=>evaluate('document.title.includes("001 Images.json")'),'restored article reopened');
    await key('Home','Home',36,2);await input('Restored edit ');
    await persistWhere(restoredNote,doc=>treeText(doc).includes('Restored edit '),'editing reopened restored workspace');assert.equal(await raw(beta),beforePreview);
    await screenshot('browser-longform-restored-validation.png');
    pass('Whole-workspace backup restores pictures, history, synopsis and word goals to an independent copy that stays active after reload');
    await checkEpubDownload({chooseTool,until,downloadDir,build,unzip,evaluate,image,synopsis,pass,proof});
    await checkRichWord({chooseTool,until,downloadDir,build,unzip,evaluate,image,synopsis,screenshot,pass,proof,
        asset:restoredRoot+'/.notelab-writing/assets/'+src.slice(14)});
    await checkBookCollection({cdp,evaluate,reload,click,key,chooseTool,submit,promptReady,until,downloadDir,build,unzip,image,screenshot,durable,pass,proof});
    await checkOutlineSections({cdp,evaluate,rendered,reload,until,key,click,tap,durable,raw,screenshot,pass,proof});
    await checkHeadingSearch({cdp,evaluate,rendered,reload,until,key,tap,durable,outlinePixels,screenshot,pass,proof});
    await checkSavedFilters({cdp,evaluate,rendered,reload,click,tap,key,chooseTool,submit,promptReady,until,durable,
        downloadDir,unzip,screenshot,build,pass,proof});
    await checkArticleSort({cdp,evaluate,rendered,reload,click,tap,key,chooseTool,submit,until,durable,saved,
        downloadDir,unzip,screenshot,pass,proof});
    // Load the exact exported HTML and ZIP assets in Chromium, not a synthetic
    // equivalent. No remote requests: only local images and an unclicked link.
    const exportRoot=join(build,'longform-export');await mkdir(join(exportRoot,'assets'),{recursive:true});
    for(const [name,bytes] of articleZip){assert.ok(name==='article.html'||/^assets\/[a-f0-9]{64}\.(png|jpg|bmp)$/.test(name));await writeFile(join(exportRoot,name),bytes);}
    await cdp('Page.navigate',{url:origin+'/longform-export/article.html'});
    await until(()=>evaluate("document.readyState==='complete'&&document.querySelectorAll('img').length===3&&Array.from(document.images).every(i=>i.complete&&i.naturalWidth===240&&i.naturalHeight===120)"),'exported HTML real image loading');
    assert.equal(await evaluate("document.querySelector('a').getAttribute('href')"),'https://example.invalid/blog-reference');
    assert.ok((await evaluate("document.querySelector('pre code').textContent")).includes('console.log("<hello>");'));
    assert.ok(await evaluate("Array.from(document.images).some(i=>i.alt==='Illustration <alt>')"));
    await screenshot('browser-longform-export-desktop-validation.png');
    await cdp('Emulation.setDeviceMetricsOverride',{width:390,height:844,deviceScaleFactor:1,mobile:true});await rendered();
    assert.ok(await evaluate('document.documentElement.scrollWidth<=innerWidth+1&&Array.from(document.images).every(i=>i.getBoundingClientRect().right<=innerWidth+1)'));
    await screenshot('browser-longform-export-mobile-validation.png');
    pass('The actual exported HTML loads every bundled image and preserves links/code on desktop and 390px mobile widths');
    assert.deepEqual(exceptions,[]);assert.deepEqual(dialogs,[]);
    assert.deepEqual(await hashes(),proof.artifacts);proof.completed=new Date().toISOString();
    await writeFile(join(build,'browser-longform-proof.json'),JSON.stringify(proof,null,2));
    await Promise.all([rm(join(build,'browser-longform-failure.json'),{force:true}),rm(join(build,'browser-longform-failure.png'),{force:true})]);
    console.log('All real-browser longform workflow checks passed.');
}catch(error){
    if(evaluate)try{
        const state=await evaluate(`({title:document.title,focus:document.activeElement?.id,area:window.Module?.editorInputArea,
            unsaved:window.Module?.editorUnsaved,pending:window.Module?.editorPersistencePending,inputPending:window.Module?.editorInputPending,
            articles:typeof FS!=='undefined'?FS.readdir('/notes').filter(n=>n.endsWith('.json')).map(n=>[n,FS.readFile('/notes/'+n,{encoding:'utf8'})]):[],notes:typeof FS!=='undefined'?FS.readdir('/notes'):[],catalog:typeof FS!=='undefined'&&FS.analyzePath(${JSON.stringify(catalogPath)}).exists?FS.readFile(${JSON.stringify(catalogPath)},{encoding:'utf8'}):null})`);
        await writeFile(join(build,'browser-longform-failure.json'),JSON.stringify({error:String(error),proof,exceptions,dialogs,state},null,2));
        await writeFile(join(build,'browser-longform-failure.png'),Buffer.from((await cdp('Page.captureScreenshot')).data,'base64'));
    }catch{}
    console.error(stderr);throw error;
}finally{
    if(cdp&&ws?.readyState===WebSocket.OPEN&&!browserClosed)try{await Promise.race([cdp('Browser.close'),sleep(1000)]);}catch{}
    try{ws?.close();}catch{}
    for(const request of pending.values())request.reject(Error('test finished'));
    server.close();server.closeAllConnections();await Promise.race([browserFinished,sleep(3000)]);
    if(!browserClosed){chrome.kill();await Promise.race([browserFinished,sleep(3000)]);}
    if(!browserClosed){chrome.kill('SIGKILL');await Promise.race([browserFinished,sleep(3000)]);}
    assert.ok(resolve(profile).startsWith(resolve(tmpdir())+sep+'notelab-longform-browser-'));
    await rm(profile,{recursive:true,force:true,maxRetries:8,retryDelay:200});
}
