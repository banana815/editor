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
    const titles=[a,b,c,d,e,f],dates=['2021-01-01','2024-11-11'];
    const bodies=[...dates,...titles.slice(2).map(n=>n+'的观测记录。')];
    const timestamps=[100,700,640,641,640,120].map(n=>Date.UTC(2021,0,2)+n);
    timestamps[1]=Date.UTC(2024,10,12)+700;
    await cdp('Emulation.setTimezoneOverride',{timezoneId:'America/Los_Angeles'});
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
    // The pinned drafts' real excerpts spell their expected local dates. Compare
    // their caption glyphs with the right-aligned date drawn in the third line.
    async function dateRows(viewport,visible,wanted){
        const side=viewport===320?230:240,top=viewport===320?142:96;
        await rendered();
        const {data}=await cdp('Page.captureScreenshot',{clip:{x:0,y:top,width:side,height:144,scale:1}});
        const masks=await evaluate(`(async()=>{
            const bitmap=await createImageBitmap(await(await fetch('data:image/png;base64,'+${JSON.stringify(data)})).blob());
            const ctx=new OffscreenCanvas(bitmap.width,bitmap.height).getContext('2d');ctx.drawImage(bitmap,0,0);bitmap.close();
            const {data:rgba,width}=ctx.getImageData(0,0,ctx.canvas.width,ctx.canvas.height);
            function mask(left,right,top,height){
                const points=[];let x0=right,x1=left,y0=top+height,y1=top;
                for(let y=top;y<top+height;y++){
                    const paper=(y*width+12)*4;
                    for(let x=left;x<right;x++){
                        const pos=(y*width+x)*4;
                        if(Math.max(...[0,1,2].map(i=>Math.abs(rgba[pos+i]-rgba[paper+i])))<55)continue;
                        points.push([x,y]); x0=Math.min(x0,x);x1=Math.max(x1,x);y0=Math.min(y0,y);y1=Math.max(y1,y);
                    }
                }
                return {points:points.map(([x,y])=>[x-x0,y-y0]),width:x1-x0+1,height:y1-y0+1,right:x1};
            }
            return [0,72].map(y=>({excerpt:mask(16,117,y+26,21),date:mask(width-110,width-10,y+47,23)}));
        })()`);
        const similarity=(left,right)=>{
            const marked=new Set(left.points.map(([x,y])=>x+','+y));let best=0;
            for(const dx of [-1,0,1])for(const dy of [-1,0,1]){
                const hits=right.points.filter(([x,y])=>marked.has((x+dx)+','+(y+dy))).length;
                best=Math.max(best,2*hits/(left.points.length+right.points.length));
            }
            return best;
        };
        return masks.map(({excerpt,date},i)=>{
            assert.ok(excerpt.points.length>100,'date reference excerpt rendered');
            if(!visible){assert.equal(date.points.length,0,'title order leaves the right side of the third line blank');return null;}
            assert.ok(date.width>=55 && date.height>=9 && side-date.right>=14 && side-date.right<=20,'date is legible and right aligned');
            const score=similarity(excerpt,date),other=similarity(masks[1-i].excerpt,date);
            assert.ok(score>.9 && score>other+.1,'right-hand glyphs match '+wanted[i]+' ('+score+' vs '+other+')');
            return {label:wanted[i],width:date.width,height:date.height,similarity:score};
        });
    }
    await reload();await active(a);
    assert.deepEqual(await evaluate(`${JSON.stringify(entries.map(([p])=>p))}.map(p=>FS.stat(p).mtime.getTime())`),timestamps,'IDBFS restores distinct sub-second timestamps and an intentional tie');
    assert.ok(!await stored(),'title order is the default');
    await order(titles);
    await dateRows(1100,false,dates);
    await manager();await key('s','KeyS',83);await sortedPreference(true);await esc();
    const recent=[b,a,d,c,e,f];await order(recent);
    const desktopDates=await dateRows(1100,true,[dates[1],dates[0]]);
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
    await key('f','KeyF',70,10);
    const focusColumn=await evaluate('Module.editorInputArea');
    const neighbor=(down,modifiers=3)=>key(down?'ArrowDown':'ArrowUp',down?'ArrowDown':'ArrowUp',down?40:38,modifiers);
    await evaluate(`window.neighborKeys=[];window.addEventListener('keydown',e=>{
        if(e.altKey && (e.ctrlKey || e.metaKey) && ['ArrowUp','ArrowDown'].includes(e.key))neighborKeys.push(e.defaultPrevented);
    },true)`);
    await key('End','End',35,2);await key('ArrowLeft','ArrowLeft',37,8);await key('ArrowLeft','ArrowLeft',37,8);
    await neighbor(true);await active(c);
    await neighbor(false,5);await active(e);await neighbor(false);await active(f);await neighbor(false);await active(a);
    await key('[','BracketLeft',219,2);await active(f);await neighbor(true);await active(e);await neighbor(true);await active(c);
    assert.deepEqual(await evaluate('Module.editorInputArea'),focusColumn,'neighbors keep the writing column in focus mode');
    const selected=await evaluate(`(()=>{const transfer=new DataTransfer();
        document.activeElement.dispatchEvent(new ClipboardEvent('copy',{clipboardData:transfer,bubbles:true,cancelable:true}));
        return transfer.getData('text/plain');})()`);
    assert.equal(selected,bodies[2].slice(-2),'the return trip restores the selected text');
    assert.deepEqual(await evaluate('neighborKeys'),Array(6).fill(true),'the manuscript owns both Ctrl and Cmd neighbor shortcuts');
    await cdp('Input.imeSetComposition',{text:'hai',selectionStart:3,selectionEnd:3});await rendered();
    await neighbor(false);await active(c);assert.equal(await evaluate('neighborKeys.at(-1)'),false,'the IME keeps its navigation keys');
    await cdp('Input.imeSetComposition',{text:'',selectionStart:0,selectionEnd:0});await rendered();

    await key('End','End',35,2);
    const prior=await durable(path(c)),addition=' 已复核。';
    await evaluate(`window.neighborSync=FS.syncfs;window.finishNeighborSave=null;
        FS.syncfs=function(populate,done){if(populate)return neighborSync.call(FS,true,done);
            window.finishNeighborSave=()=>neighborSync.call(FS,false,done);};true`);
    await cdp('Input.insertText',{text:addition});await rendered();await neighbor(false);
    await until(()=>evaluate('!!window.finishNeighborSave && Module.editorPersistencePending'),'neighbor waits for the dirty draft');
    assert.ok((await evaluate('document.title')).includes(c+'.json'));
    assert.equal(await durable(path(c)),prior);
    await evaluate('FS.syncfs=neighborSync;finishNeighborSave();true');
    await active(e);await saved(path(c),bodies[2]+addition);
    assert.deepEqual(await evaluate('Module.editorInputArea'),focusColumn);await esc();
    pass('Adjacent shortcuts follow filtered, pinned rows in focus mode, restore the selection and history, respect IME input and complete the chosen trip after a save reorders the list');

    const book='港湾最近修订';await chooseTool('collection');await tab();await tab();await key(' ','Space',32);
    await enter();await enter();await submit(book);
    const bytes=await until(()=>readFile(join(downloadDir,book+'.epub')),'download sorted filtered anthology');
    const bookTitles=await epubChapterTitles(unzip(bytes),evaluate);
    assert.deepEqual(bookTitles,[b,a,c,f,e],'downloaded EPUB follows the filtered visible list after editing C');
    await metrics(320,640,true);await cdp('Emulation.setTouchEmulationEnabled',{enabled:true,maxTouchPoints:2});
    await key('l','KeyL',76,10);await key('Home','Home',36);
    const phoneDates=await dateRows(320,true,[dates[1],dates[0]]);await screenshot('browser-longform-article-dates-phone.png');await esc();
    await manager();
    const finger=y=>({x:114,y,id:1});
    await cdp('Input.dispatchTouchEvent',{type:'touchStart',touchPoints:[finger(502)]});
    for(const y of [480,454,426]){await cdp('Input.dispatchTouchEvent',{type:'touchMove',touchPoints:[finger(y)]});await rendered();}
    await cdp('Input.dispatchTouchEvent',{type:'touchEnd',touchPoints:[]});await rendered();
    await screenshot('browser-longform-article-sort-phone.png');await tap(233,540);await sortedPreference(false);await esc();
    await key('l','KeyL',76,10);await key('Home','Home',36);await dateRows(320,false,dates);await esc();
    await row(0,a);await row(1,b);await row(2,c);
    await cdp('Emulation.setTouchEmulationEnabled',{enabled:false});await metrics(1100,760,false);
    await reload();await sortedPreference(false);await row(0,a);await row(2,c);
    assert.deepEqual(JSON.parse(await durable(path(e))),JSON.parse(doc(bodies[4]+'外部更新')));
    await cdp('Emulation.setTimezoneOverride',{timezoneId:''});
    proof.articleSort={initial:titles,recent,filtered:bookTitles,adjacentTimeDifferenceMs:timestamps[3]-timestamps[2],desktopDates,phoneDates};
    pass('The article list sorts pins and manuscripts by modification millisecond, updates after editing and refresh, shares filtered order with EPUB, and remembers the mobile title-order switch');
}
