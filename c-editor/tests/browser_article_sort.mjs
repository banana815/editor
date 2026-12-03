import assert from 'node:assert/strict';
import {readFile} from 'node:fs/promises';
import {join} from 'node:path';
import {epubChapterTitles} from './browser_epub.mjs';
import {toolsTargets} from './browser_tools.mjs';

export async function checkArticleSort({cdp,evaluate,reload,rendered,click,tap,key,chooseTool,submit,until,durable,saved,
    downloadDir,unzip,screenshot,pass,proof}){
    const relative='.notelab-restored/article-sort',root='/notes/'+relative,prefs='/notes/.notelab-recovery/appearance.json';
    const folder='A 港湾',other='B 远山';
    const [a,b,c,d,e,f]=['A 锚地','B 泊位','C 潮桥','D 山居','E 小船','F 灯影'];
    const titles=[a,b,c,d,e,f],bodies=titles.map(n=>n+'的观测记录。');
    const timestamps=[100,700,640,641,640,120].map(n=>Date.UTC(2021,0,2)+n);
    const doc=t=>JSON.stringify({type:'doc',content:[{type:'paragraph',content:[{type:'text',text:t}]}]});
    const path=n=>root+'/'+n+'.json';
    const entries=titles.map((n,i)=>[path(n),doc(bodies[i]),timestamps[i]]);
    const catalog={version:1,folders:[folder,other],articles:Object.fromEntries(titles.map((n,i)=>[n+'.json',{folder:n===d?other:folder,pinned:i<2}]))};
    const metrics=(w,h,phone)=>cdp('Emulation.setDeviceMetricsOverride',{width:w,height:h,deviceScaleFactor:1,mobile:phone});
    await cdp('Emulation.setTouchEmulationEnabled',{enabled:false});await metrics(1100,760,false);
    await evaluate(`new Promise((resolve,reject)=>{
        FS.mkdirTree(${JSON.stringify(root+'/.notelab-writing')});
        for(const [path,body,stamp] of ${JSON.stringify(entries)}){FS.writeFile(path,body);FS.utime(path,stamp,stamp);}
        FS.writeFile(${JSON.stringify(root+'/.notelab-writing/catalog.json')},${JSON.stringify(JSON.stringify(catalog))});
        FS.writeFile('/notes/.notelab-recovery/active.txt',${JSON.stringify(relative)});FS.syncfs(false,e=>e?reject(e):resolve());
    })`);
    const manager=()=>key('m','KeyM',77,10),esc=()=>key('Escape','Escape',27),enter=()=>key('Enter','Enter',13),tab=()=>key('Tab','Tab',9);
    const active=n=>until(()=>evaluate(`document.title===${JSON.stringify(n+'.json — Note Lab')} && document.activeElement.id==='editor-input'`),'writer opened '+n);
    const stored=async()=>JSON.parse(await durable(prefs))?.sortByModified;
    async function sortedPreference(value){await until(async()=>await stored()===value,'durable sortByModified='+value);}
    async function row(index,expected){
        await key('l','KeyL',76,10);await key('Home','Home',36);
        for(let i=0;i<index;i++)await key('ArrowDown','ArrowDown',40);
        await enter();
        await until(()=>evaluate(`document.activeElement.id==='editor-input' && document.title.endsWith('.json — Note Lab')`),'sidebar returns focus to writing');
        const title=await evaluate('document.title');
        assert.equal(title,expected+'.json — Note Lab','visible sidebar row '+(index+1));
    }
    async function order(expected){for(const [index,title] of expected.entries())await row(index,title);}
    await reload();await active(a);
    assert.deepEqual(await evaluate(`${JSON.stringify(entries.map(([p])=>p))}.map(p=>FS.stat(p).mtime.getTime())`),timestamps,'IDBFS restores distinct sub-second timestamps and an intentional tie');
    assert.ok(!await stored(),'title order is the default');
    await order(titles);
    await manager();await key('s','KeyS',83);await sortedPreference(true);await esc();
    const recent=[b,a,d,c,e,f];await order(recent);
    await screenshot('browser-longform-article-sort-modified.png');
    await reload();await sortedPreference(true);await order(recent);
    await key('End','End',35,2);await cdp('Input.insertText',{text:'已核对'});
    await saved(path(f),bodies[5]+'已核对');await row(2,f);
    const modified=Date.UTC(2022,0,2)+150;
    await evaluate(`new Promise((resolve,reject)=>{const p=${JSON.stringify(path(e))};
        FS.writeFile(p,${JSON.stringify(doc(bodies[4]+'外部更新'))});FS.utime(p,${modified},${modified});
        FS.syncfs(false,e=>e?reject(e):resolve());})`);
    const toolbar=toolsTargets(1100,760);await click(...toolbar.open);await click(...toolbar.tab('article'));await click(...toolbar.item(6));
    await order([b,a,f,e,d,c]);
    await manager();await click(700,350);await click(200,166);
    const filtered=[b,a,f,e,c];await order(filtered);
    const book='港湾最近修订';await chooseTool('collection');await tab();await tab();await key(' ','Space',32);
    await enter();await enter();await submit(book);
    const bytes=await until(()=>readFile(join(downloadDir,book+'.epub')),'download sorted filtered anthology');
    const bookTitles=await epubChapterTitles(unzip(bytes),evaluate);
    assert.deepEqual(bookTitles,filtered,'downloaded EPUB follows the filtered visible list order');
    await metrics(320,640,true);await cdp('Emulation.setTouchEmulationEnabled',{enabled:true,maxTouchPoints:2});
    await manager();
    const finger=y=>({x:114,y,id:1});
    await cdp('Input.dispatchTouchEvent',{type:'touchStart',touchPoints:[finger(502)]});
    for(const y of [480,454,426]){await cdp('Input.dispatchTouchEvent',{type:'touchMove',touchPoints:[finger(y)]});await rendered();}
    await cdp('Input.dispatchTouchEvent',{type:'touchEnd',touchPoints:[]});await rendered();
    await screenshot('browser-longform-article-sort-phone.png');await tap(233,540);await sortedPreference(false);await esc();
    await row(0,a);await row(1,b);await row(2,c);
    await cdp('Emulation.setTouchEmulationEnabled',{enabled:false});await metrics(1100,760,false);
    await reload();await sortedPreference(false);await row(0,a);await row(2,c);
    assert.deepEqual(JSON.parse(await durable(path(e))),JSON.parse(doc(bodies[4]+'外部更新')));
    proof.articleSort={initial:titles,recent,filtered:bookTitles,adjacentTimeDifferenceMs:timestamps[3]-timestamps[2]};
    pass('The article list sorts pins and manuscripts by modification millisecond, updates after editing and refresh, shares filtered order with EPUB, and remembers the mobile title-order switch');
}
