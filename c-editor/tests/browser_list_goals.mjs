import assert from 'node:assert/strict';

export async function checkListGoals({cdp,evaluate,rendered,reload,activeArticle,until,key,click,chooseTool,submit,
    durable,screenshot,pass,proof}) {
    const relative='.notelab-restored/list-goals',root='/notes/'+relative,title='01 水文记录',folder='沿岸';
    const meta=root+'/.notelab-writing/catalog.json';
    const doc=lines=>JSON.stringify({type:'doc',content:lines.map(text=>({type:'paragraph',content:[{type:'text',text}]}))});
    const manuscripts=[[title,['潮汐 charts','新 船'],folder,false],['02 渡船',['旧港.'],folder,false],
        ['03 航线资料',['册 notes'],folder,true],['04 灯塔',['North dock'],'外港',false]];
    const catalog={version:1,folders:[folder,'外港'],articles:Object.fromEntries(manuscripts.map(([name,,group,material])=>[
        name+'.json',{folder:group,material,tags:'核稿'}]))};
    await cdp('Emulation.setDeviceMetricsOverride',{width:1100,height:760,deviceScaleFactor:1,mobile:false});
    await cdp('Emulation.setTouchEmulationEnabled',{enabled:false});
    await evaluate(`new Promise((r,j)=>{FS.mkdirTree(${JSON.stringify(root+'/.notelab-writing')});
        for(const [name,body] of ${JSON.stringify(manuscripts.map(([name,lines])=>[name+'.json',doc(lines)]))})
            FS.writeFile(${JSON.stringify(root+'/')}+name,body);
        FS.writeFile(${JSON.stringify(meta)},${JSON.stringify(JSON.stringify(catalog))});
        FS.writeFile('/notes/.notelab-recovery/active.txt',${JSON.stringify(relative)});FS.syncfs(false,e=>e?j(e):r());})`);
    await reload();await activeArticle(title);
    const manager=()=>key('m','KeyM',77,10),esc=()=>key('Escape','Escape',27);
    const panel=()=>chooseTool('listStats'),goal=()=>click(697,196);
    const promptReady=()=>until(()=>evaluate(`document.activeElement.id==='editor-input'&&Module.editorInputArea.h<100&&Module.editorInputArea.y>200`),'list target input');
    const selectFolder=async()=>{await manager();await click(650,350);await click(200,230);};
    const clearFilters=async()=>{await manager();await click(200,470);await esc();};
    const catalogGoals=async()=>JSON.parse(await durable(meta))?.writingGoals||{};
    async function goalSaved(where,target,unit){
        await until(async()=>{
            const value=(await catalogGoals())[where];
            return target?value?.target===target && value?.unit===unit:!value;
        },'IndexedDB writing target '+JSON.stringify([where,target,unit]));
    }
    async function set(where,target,unit) {
        await goal();await promptReady();await key(unit==='words'?'ArrowDown':'ArrowUp',unit==='words'?'ArrowDown':'ArrowUp',unit==='words'?40:38);
        await submit(String(target));await goalSaved(where,target,unit);await rendered();
    }
    const hasText=text=>evaluate(`(()=>{const bytes=new TextEncoder().encode(${JSON.stringify(text)});
        for(let i=HEAPU8.indexOf(bytes[0]);i>=0;i=HEAPU8.indexOf(bytes[0],i+1))if(bytes.every((b,j)=>HEAPU8[i+j]===b))return true;
        return false;})()`);
    async function progress(where,current,target,unit) {
        const full=(where?'文件夹正文目标':'全库正文目标')+'：'+current+' / '+target+' '+(unit==='words'?'词':'字符');
        await until(()=>hasText(full),'displayed goal '+full);await rendered();
        const shot=(await cdp('Page.captureScreenshot',{clip:{x:288,y:296,width:518,height:60,scale:1}})).data;
        const bar=await evaluate(`(async()=>{const image=await createImageBitmap(await(await fetch('data:image/png;base64,'+${JSON.stringify(shot)})).blob());
            const ctx=new OffscreenCanvas(image.width,image.height).getContext('2d');ctx.drawImage(image,0,0);image.close();
            const {data:p,width,height}=ctx.getImageData(0,0,ctx.canvas.width,ctx.canvas.height);let best=0;
            for(let y=0;y<height;y++){let run=0;for(let x=0;x<width;x++){const i=(y*width+x)*4;
                if(p[i+1]>p[i]+20&&p[i+1]>p[i+2]+10)best=Math.max(best,++run);else run=0;}}
            return best;})()`);
        assert.ok(bar>10,'a painted progress bar accompanies '+full);
        return bar;
    }
    async function hidden() {
        await panel();await rendered();
        const shot=(await cdp('Page.captureScreenshot',{clip:{x:673,y:183,width:48,height:26,scale:1}})).data;
        const glyphs=await evaluate(`(async()=>{const image=await createImageBitmap(await(await fetch('data:image/png;base64,'+${JSON.stringify(shot)})).blob());
            const ctx=new OffscreenCanvas(image.width,image.height).getContext('2d');ctx.drawImage(image,0,0);image.close();
            const rgba=ctx.getImageData(0,0,ctx.canvas.width,ctx.canvas.height).data;let count=0;
            for(let i=0;i<rgba.length;i+=4)if(rgba[i+1]<130)count++;return count;})()`);
        assert.equal(glyphs,0,'nonproject filters leave the target button out of the title bar');
        await goal();assert.notEqual(await evaluate('document.activeElement.id'),'editor-input');await esc();
    }
    await panel();await goal();await esc();assert.deepEqual(await catalogGoals(),{});
    await set('',44,'characters');const wholeBar=await progress('',22,44,'characters');
    await click(610,562);assert.equal(await progress('',22,44,'characters'),wholeBar);await screenshot('browser-writing-workspace-goal.png');await esc();
    await selectFolder();await panel();await set(folder,14,'words');const folderBar=await progress(folder,7,14,'words');
    await click(610,562);assert.equal(await progress(folder,7,14,'words'),folderBar);
    const edited=root+'/02 渡船.json';
    await evaluate(`new Promise((r,j)=>{FS.writeFile(${JSON.stringify(edited)},${JSON.stringify(doc(['旧港. 新水闸']))});FS.syncfs(false,e=>e?j(e):r());})`);
    await click(760,562);const updatedBar=await progress(folder,10,14,'words');
    assert.ok(Math.abs(updatedBar-folderBar*10/7)<3,'refresh repaints the progress from the updated ordinary manuscript');await screenshot('browser-writing-folder-goal.png');
    const expected={'':{target:44,unit:'characters'},[folder]:{target:14,unit:'words'}};
    assert.deepEqual(await catalogGoals(),expected);
    await esc();await reload();await activeArticle(title);await panel();assert.ok(Math.abs(await progress('',25,44,'characters')-wholeBar*25/22)<3);await esc();
    await selectFolder();await panel();assert.equal(await progress(folder,10,14,'words'),updatedBar);await set(folder,0,'words');await esc();
    assert.deepEqual(await catalogGoals(),{'':expected['']});
    await manager();await click(200,410);await submit('核稿');await esc();await hidden();
    await clearFilters();await manager();await click(650,410);await esc();await hidden();
    await clearFilters();await manager();await click(750,530);await esc();
    await panel();await progress('',25,44,'characters');await esc();
    await manager();await click(750,530);await esc();await hidden();
    await clearFilters();await panel();await set('',0,'characters');await esc();await reload();await activeArticle(title);
    assert.deepEqual(await catalogGoals(),{});
    proof.listGoals={wholeBar,folderBar,updatedBar,beforeClear:expected};
    pass('Workspace and folder targets count manuscript progress, retain independent units through refresh and restart, hide under extra filters and clear independently at zero');
}
