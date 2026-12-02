import assert from 'node:assert/strict';
import {createHash} from 'node:crypto';
import {mkdir,readFile} from 'node:fs/promises';
import {join} from 'node:path';

export async function checkManuscriptGeometry({cdp,evaluate,rendered,reload,activeArticle,until,key,click,chooseTool,
    holdPickerSaves,durable,screenshot,profile,proof,pass}) {
    const root='/notes/.notelab-restored/layout-check',title='河口早班船',path=root+'/'+title+'.json';
    const prefs='/notes/.notelab-recovery/appearance.json',positions=root+'/.notelab-recovery/positions.json';
    const width=1440,height=860;
    const ordinary=['工人清早便来到下游的渡口。','船离岸后，轮机的声音渐渐小了。','从石桥量起，潮线一直延伸到南边。'];
    const colored=['潮位记录 · 一号','潮位记录 · 二号','潮位记录 · 三号'];
    const draft={type:'doc',content:Array.from({length:52},(_,i)=>{
        const red=i>=25&&i<=27,text=red?colored[i-25]:'第 '+(i+1)+' 站　'+ordinary[i%ordinary.length];
        return {type:'paragraph',content:[{type:'text',text,...(red?{marks:[{type:'textStyle',attrs:{color:'#b40040'}}]}:{})}]};
    })};
    const source=JSON.stringify(draft),selection='青灯',suffix=' 末班船上亮着一盏'+selection;
    await cdp('Emulation.setDeviceMetricsOverride',{width,height,deviceScaleFactor:1,mobile:false});
    await cdp('Emulation.setTouchEmulationEnabled',{enabled:false});
    await evaluate(`new Promise((r,j)=>{FS.mkdirTree(${JSON.stringify(root)});FS.writeFile(${JSON.stringify(path)},${JSON.stringify(source)});
        FS.writeFile('/notes/.notelab-recovery/active.txt','.notelab-restored/layout-check');FS.syncfs(false,e=>e?j(e):r());})`);
    await reload();await activeArticle(title);
    const selectionText=()=>evaluate(`(()=>{const data=new DataTransfer();document.activeElement.dispatchEvent(new ClipboardEvent('copy',
        {clipboardData:data,bubbles:true,cancelable:true}));return data.getData('text/plain');})()`);
    const metrics=async()=>{
        await rendered();const area=await evaluate('Module.editorInputArea');
        const {data}=await cdp('Page.captureScreenshot',{clip:{x:area.x,y:area.y,width:area.w,height:area.h,scale:1}});
        const centers=await evaluate(`(async()=>{const image=await createImageBitmap(await(await fetch('data:image/png;base64,'+${JSON.stringify(data)})).blob());
            const ctx=new OffscreenCanvas(image.width,image.height).getContext('2d');ctx.drawImage(image,0,0);image.close();
            const {data:p,width,height}=ctx.getImageData(0,0,ctx.canvas.width,ctx.canvas.height),bands=[];
            for(let y=0;y<height;y++){let red=0;for(let x=0;x<width;x++){const i=(y*width+x)*4;if(p[i]>130&&p[i+1]<70&&p[i+2]<130&&p[i]-p[i+1]>100)red++;}
                if(red>1){const last=bands.at(-1);if(last&&y<=last[1]+3)last[1]=y;else bands.push([y,y]);}}
            return bands.map(([a,b])=>(a+b)/2);})()`);
        return {width:area.w,x:area.x,centers,gap:centers.length===3?(centers[2]-centers[0])/2:null};
    };
    const wheel=async deltaY=>{await cdp('Input.dispatchMouseEvent',{type:'mouseWheel',x:700,y:420,deltaX:0,deltaY});await rendered();};
    const setting=async state=>until(async()=>{const v=JSON.parse(await durable(prefs));return v?.columnWidth===state&&v?.lineSpacing===state;},
        'durable writing width and line spacing '+state);
    async function next(){await chooseTool('columnWidth');await chooseTool('lineSpacing');}
    async function exportAndPreview(directory) {
        const downloads=join(profile,directory);await mkdir(downloads);
        await cdp('Browser.setDownloadBehavior',{behavior:'allow',downloadPath:downloads});await chooseTool('html');
        const html=await until(()=>readFile(join(downloads,title+'.html'),'utf8'),'writing geometry HTML download');
        assert.ok(html.includes(suffix.trim()));
        await chooseTool('preview');await click(1140,275);await key('Home','Home',36);await rendered();
        const page=(await cdp('Page.captureScreenshot',{clip:{x:850,y:115,width:565,height:360,scale:1}})).data;
        const pixels=await evaluate(`(async()=>{const image=await createImageBitmap(await(await fetch('data:image/png;base64,'+${JSON.stringify(page)})).blob());
            const ctx=new OffscreenCanvas(image.width,image.height).getContext('2d');ctx.drawImage(image,0,0);image.close();
            const px=ctx.getImageData(0,0,ctx.canvas.width,ctx.canvas.height).data;
            let ink=0;for(let i=0;i<px.length;i+=4)if(px[i]<160&&px[i+1]<160&&px[i+2]<160)ink++;
            return ink;})()`);
        assert.ok(pixels>800,'the captured publishing preview contains rendered manuscript text');
        const pageHash=createHash('sha256').update(Buffer.from(page,'base64')).digest('hex');
        await click(width-34,74);await activeArticle(title);return {html,pageHash};
    }
    await key('End','End',35,2);await holdPickerSaves();await cdp('Input.insertText',{text:suffix});
    await until(()=>evaluate('!!window.finishPickerSave && Module.editorPersistencePending'),'unfinished draft save');
    for(const _ of selection)await key('ArrowLeft','ArrowLeft',37,8);
    let standard=await metrics();
    for(let n=0;n<28&&standard.gap===null;n++){await wheel(-150);standard=await metrics();}
    assert.ok(standard.gap>0,'the three manuscript landmarks are visible');
    for(let n=0;n<30&&standard.centers[0]>55;n++){await wheel(48);standard=await metrics();}
    assert.ok(standard.gap>0 && standard.centers[0]<65,'first landmark near the viewport top');
    await next();const wide=await metrics();
    assert.ok(wide.width>standard.width && wide.gap>standard.gap,'wide and loose expand actual column and text baselines');
    assert.ok(Math.abs(wide.centers[0]-standard.centers[0])<24,'offscreen selection leaves the same line in view');
    assert.equal(await selectionText(),selection);
    assert.equal(await durable(path),source,'geometry actions preserve pending draft bytes and save state');
    await evaluate('FS.syncfs=originalPickerSync;finishPickerSave(true);true');await setting(1);
    await until(async()=>(await durable(path)).includes(suffix.trim())&&!await evaluate('Module.editorPersistencePending'),'pending text persists with layout');
    await until(async()=>{const p=JSON.parse(await durable(positions))?.articles?.[0];return p?.name===title+'.json'&&p.manual&&!p.caretVisible;},'saved reading position after layout change');
    await reload();await activeArticle(title);
    const reopened=await metrics();assert.equal(reopened.width,wide.width);assert.equal(reopened.gap,wide.gap);
    assert.ok(Math.abs(reopened.centers[0]-wide.centers[0])<4);assert.equal(await selectionText(),selection);
    const widePreview=await exportAndPreview('layout-wide');
    await key('f','KeyF',70,10);await click(48,22);await click(100,45+7.5*44);await click(100,45+8.5*44);
    await key('Escape','Escape',27);await key('Escape','Escape',27);await setting(-1);const narrow=await metrics();
    assert.ok(narrow.width<standard.width && narrow.gap<standard.gap,'narrow and tight reduce manuscript width and baseline distance');
    assert.equal(await selectionText(),selection);
    const narrowPreview=await exportAndPreview('layout-narrow');assert.deepEqual(narrowPreview,widePreview,'preview page pixels and HTML files match across writing layouts');
    await next();await setting(0);const reset=await metrics();assert.equal(reset.width,standard.width);assert.equal(reset.gap,standard.gap);
    assert.equal(await selectionText(),selection);
    await screenshot('browser-writing-column-spacing.png');
    proof.writingGeometry={standard,wide,narrow,reopened,reset};
    pass('Writing column and line spacing cycle through all three presets, survive a pending save and reload, preserve the reading line and selection, and leave preview pixels and HTML exports unchanged');
}
