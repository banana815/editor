// Start Firefox with its own temporary profile and drive the shipped WebAssembly app.
import {spawn} from 'node:child_process';
import {mkdtemp,rm,writeFile} from 'node:fs/promises';
import {tmpdir} from 'node:os';
import {manuscriptServer,verifyManuscript} from './browser_manuscript_smoke.mjs';
import {join,resolve} from 'node:path';
import {setTimeout as delay} from 'node:timers/promises';

const [directory,firefox]=process.argv.slice(2);
if(!directory || !firefox) throw Error('Usage: node test_browser_firefox.mjs WEB_BUILD FIREFOX');
const build=resolve(directory);
const server=manuscriptServer(build);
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
    const png=await verifyManuscript({keys,click,evaluate,until,ready,rendered,
        reload:()=>command('browsingContext.reload',{context,wait:'complete'}),
        capture:async()=>(await command('browsingContext.captureScreenshot',{context})).data});
    await writeFile(join(build,'firefox-writing-validation.png'),Buffer.from(png,'base64'));
    console.log('Firefox '+session.capabilities.browserVersion+' passed Unicode filename, main and keypad Enter, durable reload, selection replacement, outline heading search, Select Sentence replacement and undo, and canvas rendering.');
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
