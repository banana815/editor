// Start Firefox with its own temporary profile and drive the shipped WebAssembly app.
import assert from 'node:assert/strict';
import {spawn} from 'node:child_process';
import {createServer} from 'node:http';
import {createReadStream} from 'node:fs';
import {mkdtemp,rm,stat,writeFile} from 'node:fs/promises';
import {tmpdir} from 'node:os';
import {join,resolve} from 'node:path';
import {setTimeout as delay} from 'node:timers/promises';

const [directory,firefox]=process.argv.slice(2);
if(!directory || !firefox) throw Error('Usage: node test_browser_firefox.mjs WEB_BUILD FIREFOX');
const build=resolve(directory);
const primaryReturn='\uE006',keypadEnter='\uE007',control='\uE009',shift='\uE008',end='\uE010',left='\uE012';
const types={'notelab.html':'text/html; charset=utf-8','notelab.js':'application/javascript',
    'notelab.wasm':'application/wasm','notelab.data':'application/octet-stream'};
const server=createServer(async(req,res)=>{
    const name=req.url.slice(1);
    if(!Object.hasOwn(types,name)){res.writeHead(404).end();return;}
    try{
        const path=join(build,name),file=await stat(path);
        res.writeHead(200,{'Content-Type':types[name],'Content-Length':file.size});
        createReadStream(path).on('error',()=>res.destroy()).pipe(res);
    }catch{res.writeHead(500).end();}
});
const profile=await mkdtemp(join(tmpdir(),'notelab-firefox-'));
let browser,socket,context,startError,log='',nextId=0;
const pending=new Map(),messages=[];
function command(method,params) {
    const id=++nextId;
    return new Promise((resolve,reject)=>{
        const timeout=setTimeout(()=>{pending.delete(id);reject(Error('Firefox timed out on '+method));},30000);
        pending.set(id,message=>{
            clearTimeout(timeout);
            if(message.type==='error')reject(Error(method+' — '+message.error+' '+message.message));
            else resolve(message.result);
        });
        socket.send(JSON.stringify({id,method,params}));
    });
}
async function until(check,label,ms=25000) {
    const end=Date.now()+ms;let reason;
    while(Date.now()<end){
        try{const v=await check();if(v)return v;}catch(e){reason=e;}
        if(startError)throw startError;
        if(browser?.exitCode!=null || browser?.signalCode)throw Error('Firefox exited with '+browser.exitCode+' while waiting for '+label);
        await delay(70);
    }
    throw Error('Timed out waiting for '+label+(reason?' ('+reason.message+')':''));
}
async function evaluate(expression) {
    const r=await command('script.evaluate',{expression,target:{context},awaitPromise:true});
    if(r.type!=='success')throw Error(r.exceptionDetails?.text||'Firefox script failed');
    return r.result.value;
}
const rendered=()=>evaluate('new Promise(r=>requestAnimationFrame(()=>requestAnimationFrame(()=>r(true))))');
async function ready(){
    await until(()=>evaluate("typeof FS!=='undefined' && document.querySelector('#status').hidden && !!Module.editorInputArea && !!Module.editorInputUpdate"),'initialized editor');
    await rendered();
}
async function keys(chars,modifiers=[]){
    const actions=modifiers.map(value=>({type:'keyDown',value}));
    for(const value of chars) actions.push({type:'keyDown',value},{type:'keyUp',value});
    actions.push(...modifiers.toReversed().map(value=>({type:'keyUp',value})));
    await command('input.performActions',{context,actions:[{type:'key',id:'keyboard',actions}]});await rendered();
}
async function click(x,y){
    await command('input.performActions',{context,actions:[{type:'pointer',id:'mouse',parameters:{pointerType:'mouse'},actions:[
        {type:'pointerMove',x,y,duration:0},{type:'pointerDown',button:0},{type:'pointerUp',button:0}]}]});await rendered();
}
try{
    await new Promise((resolve,reject)=>{server.once('error',reject);server.listen(0,'127.0.0.1',resolve);});
    const args=['--headless','--no-remote','--profile',profile,'--remote-debugging-port','0','about:blank'];
    browser=spawn(firefox,args,{stdio:['ignore','pipe','pipe']});
    browser.on('error',error=>{startError=error;});
    const collect=chunk=>{log=(log+chunk).slice(-20000);};
    browser.stderr.on('data',collect); browser.stdout.on('data',collect);
    const endpoint=await until(()=>log.match(/WebDriver BiDi listening on (ws:\/\/[^\s]+)/)?.[1],'Firefox automation endpoint');
    socket=new WebSocket(new URL('/session',endpoint));
    await new Promise((resolve,reject)=>{socket.onopen=resolve;socket.onerror=reject;});
    socket.onmessage=event=>{
        const reply=JSON.parse(event.data.toString());
        if(reply.type==='event' && reply.method==='log.entryAdded'){
            messages.push(reply.params.text);if(messages.length>12)messages.shift();
        }
        if(pending.has(reply.id)){pending.get(reply.id)(reply);pending.delete(reply.id);}
    };
    socket.onclose=()=>{
        for(const finish of pending.values())finish({type:'error',error:'connection closed',message:''});
        pending.clear();
    };
    const session=await command('session.new',{capabilities:{}});
    await command('session.subscribe',{events:['log.entryAdded']});
    ({context}= (await command('browsingContext.getTree',{})).contexts[0]);
    const url='http://127.0.0.1:'+server.address().port+'/notelab.html';
    await command('browsingContext.setViewport',{context,viewport:{width:1100,height:760},devicePixelRatio:1});
    await command('browsingContext.navigate',{context,url,wait:'complete'});await ready();
    const filename='纸舟.md',path='/notes/'+filename,body='Tide 中文';
    await click(118,24);
    await until(()=>evaluate("document.activeElement.id==='editor-input'"),'new filename field');
    await keys('纸舟');await keys([keypadEnter]);
    await until(()=>evaluate('FS.analyzePath('+JSON.stringify(path)+').exists'),'article created with numeric keypad Enter');
    await click(400,200);await keys(body);
    await keys([keypadEnter]);await keys('海岸');await keys([primaryReturn]);await keys('尾声');
    async function durableText(){
        return evaluate(`new Promise((res,rej)=>{const req=indexedDB.open('/notes');req.onerror=()=>rej(req.error);
        req.onsuccess=()=>{const db=req.result;const get=db.transaction('FILE_DATA').objectStore('FILE_DATA').get(${JSON.stringify(path)});
        get.onsuccess=()=>{res(get.result?new TextDecoder().decode(get.result.contents):'');db.close()};
        get.onerror=()=>{rej(get.error);db.close()};};})`);
    }
    async function savedParagraphs(expected) {
        const encoded=JSON.stringify(expected);
        return until(async()=>{
            const html=await durableText();
            if(!html)return false;
            const contents=await evaluate(`JSON.stringify(Array.from(new DOMParser().parseFromString(${JSON.stringify(html)},'text/html').body.children,
                p=>p.tagName==='P'?p.textContent:null))`);
            const clean=await evaluate('!Module.editorUnsaved && !Module.editorPersistencePending && !Module.editorInputPending');
            return contents===encoded && clean && html;
        },'durable paragraphs '+encoded);
    }
    const saved=await savedParagraphs([body,'海岸','尾声']);
    const started=await evaluate('performance.timeOrigin');
    await command('browsingContext.reload',{context,wait:'complete'});
    await until(async()=>await evaluate('performance.timeOrigin')!==started,'new document');await ready();
    await until(()=>evaluate('document.title.includes('+JSON.stringify(filename)+')'),'restored active article');
    assert.equal(await evaluate('FS.readFile('+JSON.stringify(path)+',{encoding:"utf8"})'),saved);
    await keys([end],[control]);await keys([left],[shift]);await keys('章');
    await savedParagraphs([body,'海岸','尾章']);await rendered();
    const screenshot=await command('browsingContext.captureScreenshot',{context});
    const ink=await evaluate(`(async()=>{
        const source=await fetch('data:image/png;base64,'+${JSON.stringify(screenshot.data)});
        const bitmap=await createImageBitmap(await source.blob());
        const canvas=new OffscreenCanvas(bitmap.width,bitmap.height),ctx=canvas.getContext('2d');
        ctx.drawImage(bitmap,0,0);bitmap.close();
        const area=Module.editorInputArea,pixels=ctx.getImageData(Math.ceil(area.x),Math.ceil(area.y),160,160).data;
        let count=0;for(let i=0;i<pixels.length;i+=4)if(pixels[i]<130 && pixels[i+1]<130 && pixels[i+2]<130)count++;
        return count;
    })()`);
    assert.ok(ink>160,'Firefox must draw the restored manuscript');
    await writeFile(join(build,'firefox-writing-validation.png'),Buffer.from(screenshot.data,'base64'));
    console.log('Firefox '+session.capabilities.browserVersion+' passed Unicode filename, main and keypad Enter, durable reload, selection replacement and canvas rendering.');
}catch(error){
    if(context)try{console.error('Page:',await evaluate("JSON.stringify({title:document.title,status:document.querySelector('#status')?.textContent,area:window.Module?.editorInputArea,files:typeof FS==='undefined'?[]:FS.readdir('/notes'),focus:document.activeElement.id})"));}catch{}
    if(context && socket.readyState===WebSocket.OPEN)try{
        const snapshot=await command('browsingContext.captureScreenshot',{context});
        await writeFile(join(build,'firefox-failure-validation.png'),Buffer.from(snapshot.data,'base64'));
    }catch{}
    console.error(log,messages);throw error;
}finally{
    if(socket?.readyState===WebSocket.OPEN){try{await command('browser.close',{});}catch{}socket.close();}
    if(browser && browser.exitCode===null){
        const exited=new Promise(r=>browser.once('exit',r));
        browser.kill('SIGTERM');await Promise.race([exited,delay(2500,undefined,{ref:false})]);
        if(browser.exitCode===null && browser.signalCode===null)browser.kill('SIGKILL');
    }
    server.closeAllConnections();await new Promise(r=>server.close(r));
    await rm(profile,{recursive:true,force:true,maxRetries:3});
}
