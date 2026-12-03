// W3C WebDriver drives the system WebKitGTK MiniBrowser in an isolated profile.
import {spawn} from 'node:child_process';
import {createServer} from 'node:net';
import {mkdtemp,rm,writeFile} from 'node:fs/promises';
import {tmpdir} from 'node:os';
import {resolve,join} from 'node:path';
import {setTimeout as delay} from 'node:timers/promises';
import {manuscriptServer,verifyManuscript} from './browser_manuscript_smoke.mjs';

const [directory,executable,binary]=process.argv.slice(2);
if(!directory || !executable)throw Error('Usage: node test_browser_webkit.mjs WEB_BUILD WEBKITWEBDRIVER [MINIBROWSER]');
const build=resolve(directory),server=manuscriptServer(build),profile=await mkdtemp(join(tmpdir(),'notelab-webkit-'));
let processError,driver,log='',base,sessionId;
const listen=server=>new Promise((resolve,reject)=>{server.once('error',reject);server.listen(0,'127.0.0.1',()=>resolve(server.address().port));});
async function request(path,data,method) {
    const response=await fetch(base+path,{method:method||(data===undefined?'GET':'POST'),
        headers:{'Content-Type':'application/json'},body:data===undefined?undefined:JSON.stringify(data),
        signal:AbortSignal.timeout(35000)});
    const {value}=await response.json();
    if(!response.ok)throw Error(path+' — '+(value.message||value.error||response.status));
    return value;
}
const cmd=(path,data,method)=>request('/session/'+sessionId+path,data,method);
async function until(check,label,timeout=30000) {
    const deadline=Date.now()+timeout;let last;
    while(Date.now()<deadline) {
        try{const value=await check();if(value)return value;}catch(error){last=error;}
        if(processError)throw processError;
        if(driver?.exitCode!=null || driver?.signalCode)throw Error('WebKitWebDriver terminated while waiting for '+label);
        await delay(60);
    }
    throw Error('Timed out waiting for '+label+(last?' ('+last.message+')':''));
}
// W3C execute/async uses a callback. Resolve promises inside the page before
// returning to the driver, including animation frames and IndexedDB requests.
async function evaluate(expression) {
    const response=await cmd('/execute/async',{script:'const done=arguments[0]; Promise.resolve().then(()=>('+expression+')).then(v=>done({v}),e=>done({error:String(e)}));',args:[]});
    if(response.error)throw Error(response.error);
    return response.v;
}
const rendered=()=>evaluate('new Promise(r=>requestAnimationFrame(()=>requestAnimationFrame(()=>r(true))))');
async function ready() {
    await until(()=>evaluate("typeof FS!=='undefined' && document.querySelector('#status').hidden && !!Module.editorInputArea && !!Module.editorInputUpdate"),'initialized editor');
    await rendered();
}
async function keys(chars,modifiers=[]) {
    const actions=modifiers.map(value=>({type:'keyDown',value}));
    for(const value of chars) actions.push({type:'keyDown',value},{type:'keyUp',value});
    actions.push(...modifiers.toReversed().map(value=>({type:'keyUp',value})));
    await cmd('/actions',{actions:[{type:'key',id:'keyboard',actions}]});await rendered();
}
async function click(x,y) {
    await cmd('/actions',{actions:[{type:'pointer',id:'mouse',parameters:{pointerType:'mouse'},actions:[
        {type:'pointerMove',x,y,duration:0},{type:'pointerDown',button:0},{type:'pointerUp',button:0}]}]});
    await rendered();
}
try {
    const serverPort=await listen(server);
    const reservation=createServer();const port=await listen(reservation);
    await new Promise(r=>reservation.close(r)); base='http://127.0.0.1:'+port;
    const env={...process.env,XDG_DATA_HOME:join(profile,'data'),XDG_CONFIG_HOME:join(profile,'config'),
        XDG_CACHE_HOME:join(profile,'cache'),XDG_STATE_HOME:join(profile,'state'),GDK_BACKEND:'x11',LIBGL_ALWAYS_SOFTWARE:'1'};
    driver=spawn(executable,['--port='+port],{env,stdio:['ignore','pipe','pipe']});
    driver.on('error',e=>{processError=e;});
    const collect=chunk=>{log=(log+chunk).slice(-20000);};
    driver.stderr.on('data',collect);driver.stdout.on('data',collect);
    await until(async()=>(await request('/status')).ready,'WebKitWebDriver');
    const options={args:['--automation']};if(binary)options.binary=binary;
    const session=await request('/session',{capabilities:{alwaysMatch:{browserName:'MiniBrowser','webkitgtk:browserOptions':options}}});
    sessionId=session.sessionId;
    await cmd('/timeouts',{script:20000,pageLoad:30000});
    await cmd('/window/rect',{width:1100,height:760});
    await cmd('/url',{url:'http://127.0.0.1:'+serverPort+'/notelab.html'});await ready();
    const png=await verifyManuscript({keys,click,evaluate,until,ready,rendered,reload:()=>cmd('/refresh',{}),capture:()=>cmd('/screenshot')});
    await writeFile(join(build,'webkit-writing-validation.png'),Buffer.from(png,'base64'));
    console.log('WebKitGTK '+session.capabilities.browserVersion+' passed manuscript creation, editing, durable reload, selection replacement, outline heading search, Select Sentence replacement and undo, and canvas rendering.');
} catch(error) {
    if(sessionId)try {
        console.error('Page:',await evaluate("JSON.stringify({title:document.title,status:document.querySelector('#status')?.textContent,area:window.Module?.editorInputArea,files:typeof FS==='undefined'?[]:FS.readdir('/notes'),focus:document.activeElement.id})"));
        await writeFile(join(build,'webkit-failure-validation.png'),Buffer.from(await cmd('/screenshot'),'base64'));
    } catch {}
    console.error(log);throw error;
} finally {
    if(sessionId)try{await cmd('',undefined,'DELETE');}catch{}
    if(driver && driver.exitCode===null && !driver.signalCode){
        const exit=new Promise(r=>driver.once('exit',r));
        driver.kill('SIGTERM');await Promise.race([exit,delay(2500,undefined,{ref:false})]);
        if(driver.exitCode===null && !driver.signalCode)driver.kill('SIGKILL');
    }
    server.closeAllConnections();await new Promise(r=>server.close(r));
    await rm(profile,{recursive:true,force:true,maxRetries:3});
}
