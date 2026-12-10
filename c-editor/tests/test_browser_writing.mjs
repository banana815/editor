// Real WASM writing workflows in a fresh browser profile and isolated /notes.
// Fixture seeding and assertions use FS/IndexedDB; all edits use production UI.
import assert from 'node:assert/strict';
import {checkSearchCancel} from './browser_search_cancel.mjs';
import {checkArticleSidebar} from './browser_article_sidebar.mjs';
import {checkArticleProperties} from './browser_article_properties.mjs';
import {checkManuscriptZoom} from './browser_manuscript_zoom.mjs';
import {checkWritingAppearance} from './browser_writing_appearance.mjs';
import {checkArticleHistory} from './browser_article_history.mjs';
import {checkListStatistics} from './browser_list_statistics.mjs';
import {checkListGoals} from './browser_list_goals.mjs';
import {checkSaveExcerpt} from './browser_save_excerpt.mjs';
import {checkSentenceFocus} from './browser_sentence_focus.mjs';
import {checkSelectSentence} from './browser_select_sentence.mjs';
import {checkManuscriptGeometry} from './browser_manuscript_geometry.mjs';
import {browserTools,toolsTargets} from './browser_tools.mjs';
import {createHash} from 'node:crypto';
import {spawn} from 'node:child_process';
import {mkdtemp,readFile,writeFile,rm} from 'node:fs/promises';
import {createServer} from 'node:http';
import {tmpdir} from 'node:os';
import {join,extname,resolve,sep} from 'node:path';

const build=resolve(process.argv[2]||'c-editor/build-web');
const executable=process.argv[3]||process.env.CHROME_BIN||
    (process.platform==='darwin'?'/Applications/Google Chrome.app/Contents/MacOS/Google Chrome':'chromium');
const cpuThrottle=Number(process.env.EDITOR_TEST_CPU_THROTTLE||1);
assert.ok(Number.isFinite(cpuThrottle)&&cpuThrottle>=1&&cpuThrottle<=20);
const profile=await mkdtemp(join(tmpdir(),'notelab-writing-browser-'));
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
const alpha='/notes/000 Alpha.json',beta='/notes/001 Beta.json',restored='/notes/002 Restored.json';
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
    async function openSearch(query,path,fromToolbar=false){
        if(fromToolbar) await click(190,23);
        else await key('p','KeyP',80,10);
        await submit(query);
        if(fromToolbar) await click(250,130);
        else await key('Enter','Enter',13);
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
    const quickField=()=>until(()=>evaluate(`(()=>{const a=Module.editorInputArea,c=canvas.getBoundingClientRect();
        if(document.activeElement.id!=='editor-input' || !a)return null;
        const w=a.w*c.width/canvas.width,h=a.h*c.height/canvas.height;
        return w>80&&h>6&&h<90?{x:a.x*c.width/canvas.width,y:a.y*c.height/canvas.height,w,h}:null;})()`),'quick-open query has keyboard focus');
    async function quickOpen(modifiers=2){
        await evaluate(`(()=>{window.quickKeyCanceled=null;
            function observe(e){if(e.code!=='KeyP')return;
                window.removeEventListener('keydown',observe,true);
                setTimeout(()=>{window.quickKeyCanceled=e.defaultPrevented;},0);}
            window.addEventListener('keydown',observe,true);return true;})()`);
        await key('p','KeyP',80,modifiers);await quickField();
        assert.equal(await evaluate('quickKeyCanceled'),true,'quick open suppresses the browser print shortcut');
    }
    const activeArticle=name=>until(()=>evaluate(`document.title===${JSON.stringify(name+'.json — Note Lab')} &&
        document.activeElement.id==='editor-input' && Module.editorInputArea.h*canvas.clientHeight/canvas.height>90`),`opened ${name}`);
    async function pickArticle(name){
        await quickOpen();await cdp('Input.insertText',{text:name});await rendered();
        await key('Enter','Enter',13);await activeArticle(name);
    }
    const holdPickerSaves=()=>evaluate(`window.originalPickerSync=FS.syncfs;window.finishPickerSave=null;
        FS.syncfs=function(populate,done){
            if(populate)return originalPickerSync.call(FS,populate,done);
            window.finishPickerSave=success=>success?originalPickerSync.call(FS,false,done):done(new Error('fixture write error'));
        };true`);

    await cdp('Page.enable');await cdp('Runtime.enable');
    await cdp('Emulation.setDeviceMetricsOverride',{width:1100,height:760,deviceScaleFactor:1,mobile:false});
    if(cpuThrottle>1)await cdp('Emulation.setCPUThrottlingRate',{rate:cpuThrottle});
    await cdp('Page.navigate',{url:origin+'/notelab.html'});await cdp('Page.bringToFront');await ready();
    await evaluate('canvas.focus()');await quickOpen();
    await key('Escape','Escape',27);
    await click(118,23);await promptReady();await key('Escape','Escape',27);
    const documentFor=text=>({type:'doc',attrs:{writingUnknown:4503599627370501},content:[{type:'paragraph',content:[{type:'text',text}]}]});
    const originalAlpha=JSON.stringify(documentFor('Draft alpha alpha')),originalBeta=JSON.stringify(documentFor('Beta needle 中文'));
    const river='/notes/River.json',chinese='/notes/河岸手记.json';
    const articles=[[alpha,originalAlpha],[beta,originalBeta],
        [river,JSON.stringify(documentFor('A river in spring'))],['/notes/River journal.json',JSON.stringify(documentFor('Field notes'))],
        ['/notes/Along the River.json',JSON.stringify(documentFor('Downstream'))],[chinese,JSON.stringify(documentFor('沿着河岸向前走。'))]];
    await evaluate(`new Promise((resolve,reject)=>{for(const [name,data] of ${JSON.stringify(articles)})FS.writeFile(name,data);
        FS.syncfs(false,e=>e?reject(e):resolve());})`);
    await reload();await until(()=>evaluate('document.title.includes("000 Alpha.json")'),'first article restored');

    await quickOpen();await cdp('Input.insertText',{text:'rIVer'});await rendered();
    await screenshot('browser-writing-quick-open-desktop.png');
    await key('Enter','Enter',13);await activeArticle('River');
    await key('a','KeyA',65,2);await quickOpen(4);
    await cdp('Input.insertText',{text:'no such river title'});await rendered();await key('Escape','Escape',27);
    await activeArticle('River');await cdp('Input.insertText',{text:'selection retained'});await saved(river,'selection retained');
    await key('z','KeyZ',90,2);await saved(river,'A river in spring');
    await holdPickerSaves();
    await key('End','End',35);await cdp('Input.insertText',{text:' revised'});
    await until(()=>evaluate('!!window.finishPickerSave && Module.editorPersistencePending'),'current draft save pending');
    await quickOpen();await cdp('Input.insertText',{text:'river'});await rendered();
    await key('ArrowDown','ArrowDown',40);await key('Enter','Enter',13);await quickField();
    assert.ok((await evaluate('document.title')).includes('River.json'),'current draft remains open while its save is pending');
    await evaluate('finishPickerSave(false);delete window.finishPickerSave;true');
    await until(()=>evaluate('Module.editorUnsaved && !Module.editorPersistencePending'),'failed draft save remains retryable');
    await quickField();
    assert.equal(treeText(JSON.parse(await durable(river))),'A river in spring','failed write preserves the persisted draft');
    await key('Enter','Enter',13);
    await until(()=>evaluate('!!window.finishPickerSave && Module.editorPersistencePending'),'single Enter retries the selected article');
    await evaluate('FS.syncfs=originalPickerSync;finishPickerSave(true);true');
    await activeArticle('River journal');await saved(river,'A river in spring revised');
    await quickOpen();await key('Enter','Enter',13);await activeArticle('River');
    await holdPickerSaves();
    await key('End','End',35);await cdp('Input.insertText',{text:' again'});
    await until(()=>evaluate('!!window.finishPickerSave && Module.editorPersistencePending'),'second draft save pending');
    await quickOpen();await cdp('Input.insertText',{text:'river journal'});await rendered();
    await key('Enter','Enter',13);await quickField();await key('Escape','Escape',27);
    await evaluate('FS.syncfs=originalPickerSync;finishPickerSave(true);true');
    await saved(river,'A river in spring revised again');await activeArticle('River');
    await quickOpen();await cdp('Input.insertText',{text:'000 alpha'});await rendered();
    await key('Enter','Enter',13);await activeArticle('000 Alpha');
    pass('Quick open ranks titles, suppresses print, preserves selection on cancellation and switches only after the draft save succeeds');

    await key('h','KeyH',72,10);await submit('alpha');await submit('omega');await saved(alpha,'Draft omega omega');
    assert.equal(JSON.parse(await raw(alpha)).attrs.writingUnknown,4503599627370501);
    await key('z','KeyZ',90,2);await saved(alpha,'Draft alpha alpha');
    await key('y','KeyY',89,2);await saved(alpha,'Draft omega omega');
    const initialHistory=await until(async()=>{const records=await archives(false,'000 Alpha.json');return records.some(r=>treeText(JSON.parse(r.data))==='Draft alpha alpha')&&records;},'automatic pre-save history snapshot');
    pass('Replace all uses the browser shortcut, preserves metadata, and has one-step undo/redo with an automatic history snapshot');

    await openSearch('needle',beta,true);
    await cdp('Input.insertText',{text:'FOUND'});await saved(beta,'Beta FOUND 中文');
    await key('z','KeyZ',90,2);await saved(beta,'Beta needle 中文');
    pass('Cross-article search opens the matching article and selects the actual match for replacement');

    await openManager();await click(200,110);await submit('Blog');await propertiesMatch({folder:'Blog'});
    await click(650,110);await submit('writing,中文');await propertiesMatch({tags:'writing,中文'});
    await click(200,230);await submit('1200');await propertiesMatch({goal:1200});
    await click(200,170);await propertiesMatch({pinned:true});
    await click(650,170);await propertiesMatch({status:1});
    const chooseTool=browserTools(evaluate,click);
    await checkArticleProperties({cdp,evaluate,rendered,key,click,chooseTool,submit,promptReady,openManager,
        propertiesMatch,until,profile,raw,beta,pass,proof});
    const expectedInfo={...(await catalog()).articles['001 Beta.json']};
    await screenshot('browser-writing-properties-validation.png');await key('Escape','Escape',27);
    await reload();assert.deepEqual((await catalog()).articles['001 Beta.json'],expectedInfo);
    await openSearch('needle',beta);await openManager();
    await click(650,170);await propertiesMatch({status:2});
    await click(650,170);await propertiesMatch({status:0});
    await click(650,170);await propertiesMatch({status:1});
    assert.deepEqual((await catalog()).articles['001 Beta.json'],expectedInfo);await key('Escape','Escape',27);
    pass('Folder, tags, writing goal, pinned state and editorial status persist through reload and initialize the actual manager UI');

    await openSearch('omega',alpha);const beforePreview=await raw(alpha);
    const records=await archives(false,'000 Alpha.json');
    const versionIndex=records.findIndex(r=>r.id===initialHistory.find(r=>treeText(JSON.parse(r.data))==='Draft alpha alpha').id);
    assert.ok(versionIndex>=0&&versionIndex<8,'controlled fixture version is visible without scrolling');
    await openManager();await click(200,290);await click(200,102+versionIndex*64);
    await screenshot('browser-writing-history-validation.png');
    assert.equal(await raw(alpha),beforePreview,'preview does not mutate current article');assert.ok(await idle());
    await click(170,35);await saved(alpha,'Draft alpha alpha');
    assert.ok((await archives(false,'000 Alpha.json')).some(r=>r.data===beforePreview),'restore retains pre-restore version');
    await key('z','KeyZ',90,2);await saved(alpha,'Draft omega omega');
    await key('y','KeyY',89,2);await saved(alpha,'Draft alpha alpha');
    pass('History previews without mutation, restores through the UI, retains the previous version, and supports undo/redo');

    await openSearch('needle',beta);const beforeTrash=await raw(beta);
    await chooseTool('delete');await key('Enter','Enter',13);
    await until(async()=>!await exists(beta)&&await idle(),'article moved to trash and persisted');
    assert.equal(await durable(beta),null);
    const trash=await archives(true,'001 Beta.json');assert.equal(trash.length,1);assert.equal(trash[0].data,beforeTrash);
    assert.deepEqual(trash[0].article,expectedInfo);
    // No article is active after deletion. Use the visible controls rather
    // than a browser-owned shortcut when the native input target is disabled.
    await click(75,75);await click(650,290);await click(200,102);
    await screenshot('browser-writing-trash-validation.png');await click(170,35);await submit('002 Restored.json');
    await until(async()=>await exists(restored)&&await idle(),'trash restoration persisted');
    assert.equal(await raw(restored),beforeTrash);assert.equal(await durable(restored),beforeTrash);
    assert.deepEqual((await catalog()).articles['002 Restored.json'],expectedInfo);
    assert.equal((await archives(true,'001 Beta.json'))[0].data,beforeTrash,'recovery copy remains available');
    await reload();assert.equal(await raw(restored),beforeTrash);assert.deepEqual((await catalog()).articles['002 Restored.json'],expectedInfo);
    pass('Trash preserves exact article bytes and properties; restore as a new file survives IndexedDB reload without discarding its recovery copy');

    // A distinctive colored line lets the test measure its painted position.
    // The browser text input rectangle describes the whole writing column.
    const focusPath='/notes/000 000 Focus.json', line='河岸边的灯光 River light';
    const manuscript=documentFor(line);
    manuscript.content[0].content[0].marks=[{type:'textStyle',attrs:{color:'#b40040'}}];
    for(let i=1;i<=32;i++) manuscript.content.push(documentFor(`第 ${i} 段。我们沿着河岸向前走。`).content[0]);
    await evaluate(`new Promise((resolve,reject)=>{FS.writeFile(${JSON.stringify(focusPath)},${JSON.stringify(JSON.stringify(manuscript))});FS.syncfs(false,e=>e?reject(e):resolve());})`);
    await reload();
    await pickArticle('000 000 Focus');
    const normalLeft=await evaluate('Module.editorInputArea.x');
    await click(796,24);
    await until(()=>evaluate(`Module.editorInputArea.x<${normalLeft}`),'focus writing column centered');
    await key('F8','F8',119);

    async function paintedInk(clip,measureDensity=false){
        await rendered();
        const {data}=await cdp('Page.captureScreenshot',clip?{clip:{...clip,scale:1}}:{});
        return evaluate(`(async()=>{
            const image=await createImageBitmap(await (await fetch('data:image/png;base64,'+${JSON.stringify(data)})).blob());
            const context=new OffscreenCanvas(image.width,image.height).getContext('2d');
            context.drawImage(image,0,0);image.close();
            const {data:rgba,width}=context.getImageData(0,0,context.canvas.width,context.canvas.height);
            let first=-1,last=-1,pixels=0,detailed=0;
            for(let i=0;i<rgba.length;i+=4) {
                const matches=${clip?'rgba[i]<135 && rgba[i+1]<135 && rgba[i+2]<135':
                    'rgba[i]>130 && rgba[i+1]<70 && rgba[i+2]<130 && rgba[i]-rgba[i+1]>100'};
                if(matches) {
                    const y=Math.floor(i/(4*width));if(first<0)first=y;last=y;pixels++;
                    // A 1x glyph enlarged with nearest-neighbor sampling gives
                    // each 2x2 physical-pixel cell four identical values.
                    const x=(i/4)%width;
                    if(${measureDensity} && !(x%2) && !(y%2) && x+1<width && y+1<context.canvas.height) {
                        const edge=[i+4,i+4*width,i+4*width+4].some(j=>Math.abs(rgba[i+1]-rgba[j+1])>24);
                        if(edge)detailed++;
                    }
                }
            }
            return {pixels,detailed,rows:first<0?0:last-first+1,center:first<0?null:(first+last)/2};
        })()`);
    }
    const paintedLineY=async()=>(await paintedInk()).center;
    const midpoint=await evaluate('Module.editorInputArea.y+Module.editorInputArea.h/2');
    const centered=await paintedLineY();
    assert.ok(centered!==null && Math.abs(centered-midpoint)<18,`first line y=${centered}, center=${midpoint}`);
    await screenshot('browser-writing-typewriter-validation.png');
    await key('F8','F8',119);
    await click(48,22);
    async function checkLinePosition(row,fraction) {
        await click(100,45+(row+.5)*44);
        const expected=await evaluate(`Module.editorInputArea.y + Module.editorInputArea.h * ${fraction}`);
        const actual=await paintedLineY();
        assert.ok(actual!==null && Math.abs(actual-expected)<18,`painted line y=${actual}, target=${expected}`);
        return actual;
    }
    const upperLine=await checkLinePosition(3,1/3);
    await checkLinePosition(4,1/2);
    const lowerLine=await checkLinePosition(5,2/3);
    proof.typewriterLineY={upper:upperLine,middle:centered,lower:lowerLine};
    await key('Escape','Escape',27);
    pass('Writing Options activates typewriter scrolling and places the first painted line at the upper, middle and lower positions');
    await cdp('Input.dispatchMouseEvent',{type:'mouseWheel',x:550,y:380,deltaX:0,deltaY:72});
    const scrolled=await until(async()=>{
        const y=await paintedLineY();return y!==null && y<lowerLine-8 && {y};
    },'wheel moves the current line up');
    await sleep(650);
    const still=await paintedLineY();
    assert.ok(still!==null && Math.abs(still-scrolled.y)<3,'browsing position survives an idle cursor blink');
    await cdp('Input.insertText',{text:'续写'});
    await until(async()=>treeText(JSON.parse(await raw(focusPath)).content[0])==='续写'+line && await idle(),'typing at the first line persists');
    const resumed=await paintedLineY();
    assert.ok(resumed!==null && Math.abs(resumed-lowerLine)<3,'editing returns the line to its chosen position');
    await key('F8','F8',119);await key('Escape','Escape',27);
    await until(()=>evaluate(`Module.editorInputArea.x===${normalLeft} && document.activeElement.id==='editor-input'`),'return to the previous writing workspace');
    await chooseTool('lineUpper');
    const upperTarget=await evaluate('Module.editorInputArea.y+Module.editorInputArea.h/3');
    const normalLine=await paintedLineY();
    assert.ok(normalLine!==null && Math.abs(normalLine-upperTarget)<18,'article tools position the line in the normal workspace');
    await key('F8','F8',119);
    assert.equal(await durable(focusPath),await raw(focusPath));
    pass('Focus hides navigation, F8 centers the first line, wheel browsing holds until typing resumes, and Escape restores the workspace');

    await cdp('Emulation.setDeviceMetricsOverride',{width:390,height:844,deviceScaleFactor:2,mobile:true});
    await cdp('Emulation.setTouchEmulationEnabled',{enabled:true,maxTouchPoints:2});
    await until(()=>evaluate('canvas.width===780 && canvas.height===1688'),'phone writing viewport');
    await rendered();
    const phoneTop=await evaluate('Module.editorInputArea.y');
    async function tap(x,y){
        await cdp('Input.dispatchTouchEvent',{type:'touchStart',touchPoints:[{x,y,id:1,radiusX:2,radiusY:2,force:1}]});
        await cdp('Input.dispatchTouchEvent',{type:'touchEnd',touchPoints:[]});await rendered();
    }
    await tap(80,22);
    await until(()=>evaluate(`Module.editorInputArea.y<${phoneTop}`),'focus on phone');
    await tap(48,22);
    await until(()=>evaluate("document.activeElement.id!=='editor-input'"),'writing options owns input');
    const tick={x:13,y:101,width:18,height:19};
    assert.equal((await paintedInk(tick)).pixels,0,'paragraph focus starts unchecked');
    await tap(92,110);
    await until(async()=>(await paintedInk(tick)).pixels>4,'paragraph focus checkmark after touch');
    await screenshot('browser-writing-focus-options-phone.png');
    await key('Escape','Escape',27);
    await until(()=>evaluate(`document.activeElement.id==='editor-input' && Module.editorInputArea.y<${phoneTop}`),'dismiss options back to the focused editor');
    await cdp('Input.insertText',{text:'继续'});
    await until(async()=>treeText(JSON.parse(await raw(focusPath)).content[0])==='续写继续'+line && await idle(),'phone input resumes at previous caret');
    await key('Escape','Escape',27);
    await until(()=>evaluate(`Module.editorInputArea.y===${phoneTop}`),'second Escape returns to phone workspace');
    assert.equal(await durable(focusPath),await raw(focusPath));
    pass('Touch toggles paragraph focus in Writing Options; Escape returns input to the same caret before leaving focus');

    const bodyInk=await paintedInk(null,true);
    const toolbarInk=await paintedInk({x:64,y:10,width:48,height:27},true);
    assert.ok(bodyInk.pixels>200 && toolbarInk.pixels>60,'sampled body and toolbar glyphs are visible');
    assert.ok(bodyInk.detailed>75,`DPR 2 colored body glyphs have ${bodyInk.detailed} detailed cells`);
    assert.ok(toolbarInk.detailed>18,`DPR 2 toolbar label has ${toolbarInk.detailed} detailed cells`);
    proof.dpr2GlyphCells={body:bodyInk.detailed,toolbar:toolbarInk.detailed};
    pass('DPR 2 mixed-script body text and toolbar labels render contours at device-pixel resolution');

    await evaluate(`(()=>{const input=document.getElementById('editor-input');input.blur();canvas.focus();
        window.quickTouchFocus=false;let trustedRelease=false;
        window.addEventListener('pointerup',e=>{trustedRelease=e.isTrusted&&e.pointerType==='touch';},true);
        window.addEventListener('pointerup',()=>{trustedRelease=false;});
        const focus=input.focus.bind(input);
        input.focus=(...args)=>{if(trustedRelease)quickTouchFocus=true;return focus(...args);};return true;})()`);
    await tap(335,69);await quickField();
    assert.ok(await evaluate('quickTouchFocus'),'the touch release focuses the query while the user gesture is active');
    // Headless Chromium has no system keyboard. Exercise the reduced-height
    // viewport delivered while a keyboard occupies the lower phone screen.
    await cdp('Emulation.setDeviceMetricsOverride',{width:390,height:492,deviceScaleFactor:2,mobile:true});
    await until(()=>evaluate('canvas.width===780 && canvas.height===984'),'short phone viewport');
    await cdp('Input.insertText',{text:'河岸'});await rendered();
    const query=await quickField();
    assert.ok(query.x>=6 && query.x+query.w<=384 && query.y>=0 && query.y+query.h+57<492,'the query field and first result fit above the keyboard');
    await screenshot('browser-writing-quick-open-phone.png');
    await tap(query.x+36,query.y+query.h+57);await activeArticle('河岸手记');
    assert.equal(await text(chinese),'沿着河岸向前走。');
    pass('Touch opens Quick Open with immediate query focus, filters Chinese titles and opens a result in a short phone viewport');

    // Model a keyboard that resizes/pans only VisualViewport. The canvas
    // stays tall, so a CSS layout/window resize alone cannot pass this case.
    await cdp('Emulation.setDeviceMetricsOverride',{width:390,height:760,deviceScaleFactor:2,mobile:true});
    await until(()=>evaluate('canvas.width===780 && canvas.height===1520'),'tall phone layout viewport');
    await tap(335,69);await quickField();
    await evaluate(`(()=>{const v=window.visualViewport;
        for(const [key,value] of Object.entries({offsetLeft:18,offsetTop:40,width:350,height:220}))
            Object.defineProperty(v,key,{configurable:true,value});
        v.dispatchEvent(new Event('resize'));return true;})()`);
    const visualField=await until(async()=>{const f=await quickField();return f.x>25 && f.w<315 && f.y<160 && f.y+f.h+57<260 && f;},
        'query and first row move into the short visual viewport');
    await evaluate(`(()=>{const v=window.visualViewport;
        Object.defineProperty(v,'offsetTop',{configurable:true,value:125});
        v.dispatchEvent(new Event('scroll'));return true;})()`);
    await until(async()=>{const f=await quickField();return Math.abs(f.y-visualField.y-85)<2;},'picker follows visual viewport pan');
    await cdp('Input.insertText',{text:'River journal'});await rendered();
    const panned=await quickField();
    assert.ok(panned.x+36>=18 && panned.y+panned.h+57<345 && await evaluate('canvas.height===1520'));
    await screenshot('browser-writing-quick-open-keyboard.png');
    await tap(panned.x+36,panned.y+panned.h+57);await activeArticle('River journal');
    await evaluate(`(()=>{for(const k of ['offsetLeft','offsetTop','width','height'])delete visualViewport[k];
        visualViewport.dispatchEvent(new Event('resize'));return true;})()`);
    pass('Quick Open adapts the rendered field and a touch target to a panned visual viewport with an unchanged canvas');

    const draft='沿河札记',draftPath='/notes/'+draft+'.json',selection='逆流而上 upstream';
    const source=documentFor('');
    source.content=Array.from({length:42},(_,i)=>{
        const line=i===18?'石桥下的水声':i===32?'这一稿保留 '+selection+' 的段落。':
            '第 '+(i+1)+' 段，从小路向北走。春天的暖风吹过河岸，the path along the water slowly opens into the valley.';
        const paragraph=documentFor(line).content[0];
        if(i===18)paragraph.content[0].marks=[{type:'textStyle',attrs:{color:'#b40040'}}];
        return paragraph;
    });
    await evaluate(`new Promise((r,j)=>{FS.writeFile(${JSON.stringify(draftPath)},${JSON.stringify(JSON.stringify(source))});
        FS.syncfs(false,e=>e?j(e):r());})`);
    await cdp('Emulation.setDeviceMetricsOverride',{width:1100,height:760,deviceScaleFactor:1,mobile:false});
    await cdp('Emulation.setTouchEmulationEnabled',{enabled:false});
    await reload();await openSearch(selection,draftPath);
    const wheel=async deltaY=>{
        await cdp('Input.dispatchMouseEvent',{type:'mouseWheel',x:550,y:370,deltaX:0,deltaY});await rendered();
    };
    const editorTop=()=>evaluate('Module.editorInputArea.y*canvas.clientHeight/canvas.height');
    let marker=await paintedLineY(),top=await editorTop();
    for(let step=0;step<12 && marker===null;step++){await wheel(-400);marker=await paintedLineY();}
    assert.notEqual(marker,null,'the colored reading landmark above the selection is visible');
    for(let step=0;step<16 && marker>top+62;step++){await wheel(100);marker=await paintedLineY();}
    assert.ok(marker!==null && marker>=top && marker<top+65,'manual scroll pins the landmark near the top');
    const landmarkOffset=marker-top;
    await screenshot('browser-writing-resume-reading.png');
    const positions='/notes/.notelab-recovery/positions.json';
    const savedPositions=async(path=positions)=>JSON.parse(await durable(path))?.articles;
    const persistedArticle=(name,path)=>until(async()=>{
        return (await savedPositions(path))?.[0]?.name===name+'.json' && await idle();
    },`active writing position for ${name} committed to IndexedDB`);
    await until(async()=>{
        const state=(await savedPositions())?.[0];
        return state?.name===draft+'.json' && state.manual && !state.caretVisible && state.anchor>0 &&
            Math.abs(state.highlight2-state.highlight1)===Buffer.byteLength(selection) && await idle();
    },'idle capture durably saves the offscreen UTF-8 selection and independent reading anchor');
    await checkManuscriptZoom({evaluate,key,chooseTool,paintedInk,selection,proof,pass});
    await pickArticle('River journal');await persistedArticle('River journal');await pickArticle(draft);
    async function readingOffset(){const y=await paintedLineY();return y===null?null:y-await editorTop();}
    const returned=await readingOffset();
    assert.ok(returned!==null && Math.abs(returned-landmarkOffset)<3,'returning to the article restores the same reading position');

    await persistedArticle(draft);await reload();await activeArticle(draft);
    const reloaded=await readingOffset();
    assert.ok(reloaded!==null && Math.abs(reloaded-landmarkOffset)<3,'restart restores the captured reading position');
    await pickArticle('River journal');
    await cdp('Emulation.setDeviceMetricsOverride',{width:390,height:760,deviceScaleFactor:1,mobile:true});
    await until(()=>evaluate('canvas.width===390 && canvas.height===760'),'narrow writing viewport');
    await pickArticle(draft);
    const narrow=await readingOffset();
    assert.ok(narrow!==null && Math.abs(narrow-landmarkOffset)<42,`reflow keeps the same reading line (wide ${landmarkOffset}, narrow ${narrow})`);
    await screenshot('browser-writing-resume-narrow.png');
    const previousSignature=(await savedPositions()).find(row=>row.name===draft+'.json').fingerprint;
    await cdp('Input.insertText',{text:'桥南新稿'});
    const revised=treeText(source).replace(selection,'桥南新稿');
    await saved(draftPath,revised);
    proof.resumeLandmark={before:landmarkOffset,returned,reloaded,narrow};
    pass('Switching and reopening restore the active draft, offscreen selection and manually scrolled reading line across wide and narrow layouts');

    await until(async()=>{const row=(await savedPositions())?.[0];return row?.name===draft+'.json' &&
        row.fingerprint!==previousSignature && await idle();},'updated text signature committed before external edit');
    // Both strings have the same UTF-8 length. A length-only stale-position
    // check would resume in the middle of the externally revised manuscript.
    const external=(await raw(draftPath)).replace('桥南新稿','桥南旧稿');
    await evaluate(`new Promise((r,j)=>{FS.writeFile(${JSON.stringify(draftPath)},${JSON.stringify(external)});
        FS.syncfs(false,e=>e?j(e):r());})`);
    await reload();await activeArticle(draft);
    await cdp('Input.insertText',{text:'序 '});await saved(draftPath,'序 '+revised.replace('桥南新稿','桥南旧稿'));
    await persistedArticle(draft);
    await evaluate(`new Promise((r,j)=>{FS.unlink(${JSON.stringify(draftPath)});
        FS.syncfs(false,e=>e?j(e):r());})`);
    await reload();await activeArticle('River journal');
    pass('An external edit of the same byte length clears the stale caret, and removing the last draft reopens the next recent article');

    await persistedArticle('River journal');await rendered();
    const beforePreference=await raw('/notes/River journal.json');
    await holdPickerSaves();
    await key('Home','Home',36,2);await key('ArrowRight','ArrowRight',39);await key('ArrowRight','ArrowRight',39);
    await until(()=>evaluate('!!window.finishPickerSave'),'cursor-only preference flush is in flight');
    assert.ok(await idle(),'preference-only flush leaves document and navigation clean');
    await pickArticle('000 Alpha');
    await evaluate('FS.syncfs=originalPickerSync;finishPickerSave(false);true');
    await rendered();
    assert.equal(await raw('/notes/River journal.json'),beforePreference);
    assert.ok(await idle(),'preference write failure leaves the active document clean');
    await key('End','End',35,2);const alphaBefore=await text(alpha);
    await cdp('Input.insertText',{text:' 保存'});await saved(alpha,alphaBefore+' 保存');
    pass('An in-flight or failed reading-position sync leaves article switching and subsequent document saves available');

    const toolsTitle='工具札记',toolsPath='/notes/'+toolsTitle+'.json';
    const mixedDraft=documentFor('春水');
    mixedDraft.content[0].content[0].marks=[{type:'bold'}];
    mixedDraft.content[0].content.push({type:'text',text:'走过石桥'});
    await evaluate(`new Promise((r,j)=>{FS.writeFile(${JSON.stringify(toolsPath)},${JSON.stringify(JSON.stringify(mixedDraft))});
        FS.syncfs(false,e=>e?j(e):r());})`);
    await cdp('Emulation.setDeviceMetricsOverride',{width:1100,height:760,deviceScaleFactor:1,mobile:false});
    await reload();await pickArticle(toolsTitle);
    const desktopTools=toolsTargets(1100,760),markBox=desktopTools.indicator(0);
    const editorBox=()=>evaluate('Module.editorInputArea');
    const menuOwnsKeyboard=()=>evaluate("document.activeElement===canvas");
    const editorOwnsKeyboard=()=>evaluate("document.activeElement.id==='editor-input'");
    const toggleTools=()=>key('t','KeyT',84,10);
    const wideBox=await editorBox();
    await key('End','End',35,2);await click(...desktopTools.open);await click(...desktopTools.tab('text'));
    assert.ok(await menuOwnsKeyboard(),'tools receives keyboard input while it is open');
    assert.deepEqual(await editorBox(),wideBox);
    assert.equal((await paintedInk(markBox)).pixels,0,'plain end of the paragraph has no Bold indicator');
    await key('Escape','Escape',27);assert.ok(await editorOwnsKeyboard());
    await key('a','KeyA',65,2);await toggleTools();
    const mixedMark=await paintedInk(markBox);
    assert.ok(mixedMark.rows===1 && mixedMark.pixels>=7,`mixed Bold draws a dash (${JSON.stringify(mixedMark)})`);
    await screenshot('browser-writing-tools-mixed.png');
    await click(...desktopTools.item(0));
    async function committedMarks(expected,absent=[]){
        await until(async()=>{
            const doc=JSON.parse(await raw(toolsPath)),spans=doc.content[0].content;
            const matches=spans.every(span=>{
                const present=(span.marks||[]).map(mark=>mark.type);
                return expected.every(type=>present.includes(type)) && absent.every(type=>!present.includes(type));
            });
            return treeText(doc)==='春水走过石桥' && matches && await idle() && await durable(toolsPath)===await raw(toolsPath);
        },'selection formatting reached IndexedDB');
    }
    await committedMarks(['bold']);assert.ok(await editorOwnsKeyboard());
    await toggleTools();const activeMark=await paintedInk(markBox);
    assert.ok(activeMark.rows>=5 && activeMark.pixels>=8,`uniform Bold draws a check (${JSON.stringify(activeMark)})`);
    await screenshot('browser-writing-tools-active.png');
    assert.deepEqual(await editorBox(),wideBox);
    proof.toolsMarkInk={mixed:mixedMark,active:activeMark};
    pass('Tools keeps the manuscript viewport fixed and shows no mark, a mixed dash and an active check matching saved rich formatting');

    await key('b','KeyB',66,2);await committedMarks([],['bold']);
    assert.ok(await editorOwnsKeyboard(),'the Tools shortcut returns input to the selected range');
    await toggleTools();assert.equal((await paintedInk(markBox)).pixels,0);
    pass('Ctrl+B from Tools dismisses the menu and removes bold once across the original selection');

    await key('Tab','Tab',9);await key('Tab','Tab',9,8);await key('Home','Home',36);
    await key('ArrowRight','ArrowRight',39);await key('Enter','Enter',13);
    await committedMarks(['italic'],['bold']);assert.ok(await editorOwnsKeyboard());
    await toggleTools();await click(310,390);assert.ok(await editorOwnsKeyboard());
    await cdp('Input.insertText',{text:'新稿'});await saved(toolsPath,'新稿');
    pass('Keyboard category and command navigation applies italic to the retained range, and outside dismissal returns the next edit to that selection');

    await cdp('Emulation.setDeviceMetricsOverride',{width:320,height:260,deviceScaleFactor:2,mobile:true});
    await cdp('Emulation.setTouchEmulationEnabled',{enabled:true,maxTouchPoints:2});
    await until(()=>evaluate('canvas.width===640 && canvas.height===520'),'short narrow tools viewport');
    await rendered();const shortBox=await editorBox(),phoneTools=toolsTargets(320,260);
    await tap(...phoneTools.open);await tap(...phoneTools.tab('article'));
    assert.ok(await menuOwnsKeyboard());assert.deepEqual(await editorBox(),shortBox);
    const touchPoint=y=>({x:100,y,id:1,radiusX:2,radiusY:2,force:1});
    const swipeDistance=238-165,swipes=3;
    for(let i=0;i<swipes;i++){
        await cdp('Input.dispatchTouchEvent',{type:'touchStart',touchPoints:[touchPoint(238)]});
        for(const y of [219,201,183,165]){await cdp('Input.dispatchTouchEvent',{type:'touchMove',touchPoints:[touchPoint(y)]});await rendered();}
        await cdp('Input.dispatchTouchEvent',{type:'touchEnd',touchPoints:[]});await rendered();
        assert.ok(await menuOwnsKeyboard(),'scrolling the tool list leaves it open');
    }
    await screenshot('browser-writing-tools-short-phone.png');
    const background={x:5,y:102,width:6,height:6};
    assert.equal((await paintedInk(background)).pixels,0,'workspace initially uses light paper');
    const [themeX,themeY]=phoneTools.item(12);
    await tap(themeX,themeY-swipes*swipeDistance);
    assert.ok(await editorOwnsKeyboard());assert.deepEqual(await editorBox(),shortBox);
    assert.ok((await paintedInk(background)).pixels>20,'scrolled theme command switched the workspace to dark');
    assert.equal(await text(toolsPath),'新稿');
    pass('A short 320-point phone viewport scrolls the article commands by touch and switches the theme without moving or editing the manuscript');

    await checkWritingAppearance({cdp,evaluate,rendered,reload,activeArticle,until,key,click,chooseTool,
        durable,raw,paintedInk,screenshot,pass,proof,profile});

    await checkArticleSidebar({cdp,evaluate,rendered,reload,activeArticle,persistedArticle,pickArticle,until,
        key,click,tap,raw,text,saved,durable,treeText,screenshot,pass,proof});

    await checkSearchCancel({root:'/notes/.notelab-restored/field-journal',evaluate,key,submit,rendered,until,activeArticle,proof,pass});
    await checkArticleHistory({cdp,evaluate,rendered,reload,activeArticle,pickArticle,quickField,holdPickerSaves,
        until,key,tap,chooseTool,saved,durable,paintedInk,screenshot,pass,proof});
    await checkListStatistics({cdp,evaluate,rendered,reload,activeArticle,until,key,click,tap,chooseTool,submit,
        screenshot,pass,proof});
    await checkListGoals({cdp,evaluate,rendered,reload,activeArticle,until,key,click,chooseTool,submit,
        durable,screenshot,pass,proof});
    await checkManuscriptGeometry({cdp,evaluate,rendered,reload,activeArticle,until,key,click,chooseTool,
        holdPickerSaves,durable,screenshot,profile,proof,pass});
    await checkSaveExcerpt({cdp,evaluate,reload,rendered,activeArticle,pickArticle,until,key,chooseTool,submit,
        promptReady,raw,durable,paintedInk,screenshot,proof,pass});
    await checkSentenceFocus({cdp,evaluate,rendered,reload,activeArticle,until,key,tap,chooseTool,
        durable,raw,screenshot,proof,pass});
    await checkSelectSentence({cdp,evaluate,rendered,reload,activeArticle,key,tap,click,saved,durable,screenshot,pass,proof});

    const typingRoot='.notelab-restored/harbour-typing',typingTitle='港湾观察',typingPath='/notes/'+typingRoot+'/'+typingTitle+'.json';
    const notebook=documentFor('河岸记录。');
    await evaluate(`new Promise((resolve,reject)=>{FS.mkdirTree(${JSON.stringify('/notes/'+typingRoot)});
        FS.writeFile(${JSON.stringify(typingPath)},${JSON.stringify(JSON.stringify(notebook))});
        FS.writeFile('/notes/.notelab-recovery/active.txt',${JSON.stringify(typingRoot)});
        FS.syncfs(false,e=>e?reject(e):resolve());})`);
    await reload();await activeArticle(typingTitle);await key('End','End',35,2);await key('Enter','Enter',13);
    const runs=[{type:'text',text:'清晨 Tide。'},{type:'text',text:'船已靠岸。',marks:[{type:'bold'}]},
        {type:'text',text:'风停了。'},{type:'text',text:'归航。',marks:[{type:'italic'}]}];
    const shortcuts={bold:['b','KeyB',66],italic:['i','KeyI',73]};
    for(const run of runs){
        const toggle=shortcuts[run.marks?.[0].type];
        if(toggle)await key(...toggle,2);
        for(const char of run.text){await cdp('Input.insertText',{text:char});await rendered();}
        if(toggle)await key(...toggle,2);
    }
    const typedDocumentFor=content=>({...notebook,content:[...notebook.content,{type:'paragraph',content}]});
    const typedText=treeText(notebook)+runs.map(run=>run.text).join('');
    await saved(typingPath,typedText);
    const typedBytes=await durable(typingPath);
    assert.deepEqual(JSON.parse(typedBytes),typedDocumentFor(runs));
    const undoDocument=typedDocumentFor(runs.slice(0,-1));
    await key('z','KeyZ',90,2);await saved(typingPath,treeText(undoDocument));
    assert.deepEqual(JSON.parse(await durable(typingPath)),undoDocument,'one undo removes the final italic typing group');
    await key('z','KeyZ',90,10);await saved(typingPath,typedText);assert.equal(await durable(typingPath),typedBytes);
    await reload();await activeArticle(typingTitle);assert.equal(await raw(typingPath),typedBytes);
    pass('Typing Chinese and English one character at a time preserves compact plain, bold and italic runs through undo, redo and durable reload');

    const arrow=(right,extend=false)=>key(right?'ArrowRight':'ArrowLeft',right?'ArrowRight':'ArrowLeft',right?39:37,extend?8:0);
    for(const forward of [true,false])for(const right of [false,true]){
        await key('Home','Home',36,2);
        for(let i=0;i<(forward?1:4);i++)await arrow(true);
        for(let i=0;i<3;i++)await arrow(forward,true);
        await arrow(right);await cdp('Input.insertText',{text:'校'});
        const start=right?'河岸记录校。':'河校岸记录。';
        await saved(typingPath,typedText.replace('河岸记录。',start));
        await key('z','KeyZ',90,2);await saved(typingPath,typedText);
        assert.equal(await durable(typingPath),typedBytes,'undo restores the same rich document after collapsing the selection');
    }
    pass('Left and Right collapse either direction of a three-character Chinese selection to the corresponding edge before typing');
    assert.deepEqual(exceptions,[]);assert.deepEqual(dialogs,[]);
    assert.deepEqual(await hashes(),proof.artifacts);proof.completed=new Date().toISOString();
    await writeFile(join(build,'browser-writing-proof.json'),JSON.stringify(proof,null,2));
    await Promise.all([rm(join(build,'browser-writing-failure.json'),{force:true}),rm(join(build,'browser-writing-failure.png'),{force:true})]);
    console.log('All real-browser writing workflow checks passed.');
}catch(error){
    if(evaluate)try{
        const state=await evaluate(`({title:document.title,focus:document.activeElement?.id,area:Module.editorInputArea,
            unsaved:Module.editorUnsaved,pending:Module.editorPersistencePending,inputPending:Module.editorInputPending,
            notes:typeof FS!=='undefined'?FS.readdir('/notes'):[],catalog:typeof FS!=='undefined'&&FS.analyzePath(${JSON.stringify(catalogPath)}).exists?FS.readFile(${JSON.stringify(catalogPath)},{encoding:'utf8'}):null})`);
        await writeFile(join(build,'browser-writing-failure.json'),JSON.stringify({error:String(error),proof,exceptions,dialogs,state},null,2));
        await writeFile(join(build,'browser-writing-failure.png'),Buffer.from((await cdp('Page.captureScreenshot')).data,'base64'));
    }catch{}
    console.error(stderr);throw error;
}finally{
    if(cdp&&ws?.readyState===WebSocket.OPEN&&!browserClosed)try{await Promise.race([cdp('Browser.close'),sleep(1000)]);}catch{}
    try{ws?.close();}catch{}
    for(const request of pending.values())request.reject(Error('test finished'));
    server.close();server.closeAllConnections();await Promise.race([browserFinished,sleep(3000)]);
    if(!browserClosed){chrome.kill();await Promise.race([browserFinished,sleep(3000)]);}
    if(!browserClosed){chrome.kill('SIGKILL');await Promise.race([browserFinished,sleep(3000)]);}
    await rm(profile,{recursive:true,force:true,maxRetries:8,retryDelay:200});
}
