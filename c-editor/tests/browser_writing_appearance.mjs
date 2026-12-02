import assert from 'node:assert/strict';
import {mkdir,readFile} from 'node:fs/promises';
import {join} from 'node:path';
import {toolsTargets} from './browser_tools.mjs';

export async function checkWritingAppearance({cdp,evaluate,rendered,reload,activeArticle,until,key,click,chooseTool,
    durable,raw,paintedInk,screenshot,pass,proof,profile}) {
    const prefs='/notes/.notelab-recovery/appearance.json';
    const relative='.notelab-restored/appearance-review',title='潮汐手记',file=title+'.json';
    const path='/notes/'+relative+'/'+file;
    const span=(text,color)=>({type:'text',text,...(color?{marks:[{type:'textStyle',attrs:{color}}]}:{})});
    const paragraph=(...content)=>({type:'paragraph',content});
    const draft={type:'doc',content:[
        paragraph(span('潮汐 TIDE','#b40040'),span('　潮痕向旧防波堤外延伸。我们顺着露出的石阶往下走，木桩上留着昨夜的水线。' +
            '港口值班室刚送来风向记录，船工用铅笔在旧海图上标出早班渡轮的位置。走进背风处，还能听见修船棚里断断续续的敲击声。')),
        paragraph(span('绿色浮标 Green buoy','#24ce70')),
        paragraph(span('上午八时，东岸的绿色浮标刚露出水面。从码头看过去，它与对面的石塔几乎重叠。')),
        paragraph(span('我们记下岸线的位置，把卷尺交给在桥头等候的测量员。')),
        paragraph(span('退潮后露出的白沙上布满了鸟爪的细痕。几只白鹭停在浅滩边缘，等最后一艘小艇驶过。'))
    ]};
    const source=JSON.stringify(draft);
    async function exported(directory) {
        const downloads=join(profile,directory);await mkdir(downloads);
        await cdp('Browser.setDownloadBehavior',{behavior:'allow',downloadPath:downloads});
        const files={};
        for(const command of ['json','html']){
            await chooseTool(command);
            files[command]=await until(()=>readFile(join(downloads,title+'.'+command),'utf8'),directory+' '+command+' download');
        }
        return files;
    }
    async function persisted(fields) {
        await until(async()=>{
            const value=JSON.parse(await durable(prefs));
            return Object.entries(fields).every(([name,expected])=>value?.[name]===expected);
        },'durable appearance '+JSON.stringify(fields));
    }
    await cdp('Emulation.setTouchEmulationEnabled',{enabled:false});
    await cdp('Emulation.setDeviceMetricsOverride',{width:1100,height:760,deviceScaleFactor:1,mobile:false});
    await persisted({dark:true});
    await evaluate(`new Promise((r,j)=>{
        FS.mkdirTree(${JSON.stringify('/notes/'+relative)});
        FS.writeFile(${JSON.stringify(path)},${JSON.stringify(source)});
        FS.writeFile('/notes/.notelab-recovery/active.txt',${JSON.stringify(relative)});
        FS.syncfs(false,e=>e?j(e):r());})`);
    await reload();await activeArticle(title);
    const home=()=>key('Home','Home',36,2),toggleTypewriter=()=>key('F8','F8',119);
    const toggleParagraph=()=>key('F8','F8',119,8);
    await home();
    const initial=JSON.parse(await durable(prefs));
    if(initial.typewriter)await toggleTypewriter();
    if(initial.paragraphFocus)await toggleParagraph();
    if(initial.lineMarker)await chooseTool('lineMarker');
    await key('0','Digit0',48,2);
    await chooseTool('theme');
    const baseInk=await paintedInk();
    const plain=await exported('appearance-baseline');
    await chooseTool('theme');
    await chooseTool('zoomIn');await chooseTool('zoomIn');
    await chooseTool('lineMarker');await chooseTool('lineLower');await toggleParagraph();
    await toggleTypewriter();
    const wanted={dark:true,fontPoints:24,typewriter:false,typewriterBand:1,paragraphFocus:true,lineMarker:true};
    await persisted(wanted);
    await reload();await activeArticle(title);await home();
    const box=await evaluate('Module.editorInputArea');

    // Count the solid marker surface across the manuscript, excluding glyphs.
    // The green paragraph provides an independent sample of paragraph dimming.
    async function paper() {
        await rendered();
        const {data}=await cdp('Page.captureScreenshot',{clip:{x:box.x,y:box.y,width:box.w,height:box.h,scale:1}});
        return evaluate(`(async()=>{
            const bitmap=await createImageBitmap(await(await fetch('data:image/png;base64,'+${JSON.stringify(data)})).blob());
            const canvas=new OffscreenCanvas(bitmap.width,bitmap.height),ctx=canvas.getContext('2d');
            ctx.drawImage(bitmap,0,0);bitmap.close();
            const {data:rgba,width,height}=ctx.getImageData(0,0,canvas.width,canvas.height);
            const rows=[];let paper=0,lightPaper=0,green=0;
            for(let y=0;y<height;y++){
                let filled=0;
                for(let x=0;x<width;x++){
                    const i=(y*width+x)*4,r=rgba[i],g=rgba[i+1],b=rgba[i+2];
                    if((r===39&&g===46&&b===51)||(r===241&&g===245&&b===241))filled++;
                    if(r===27&&g===32&&b===38)paper++;
                    if(r===255&&g===255&&b===253)lightPaper++;
                    if(g>r+28&&g>b+15)green=Math.max(green,g);
                }
                if(filled>width*.2)rows.push(y);
            }
            return {first:rows[0]??null,last:rows.at(-1)??null,count:rows.length,green,paper:paper/(width*height),lightPaper:lightPaper/(width*height)};
        })()`);
    }
    const first=await paper(),enlarged=await paintedInk();
    assert.ok(first.paper>.5,'the manuscript uses dark paper after reload');
    assert.ok(enlarged.rows>baseInk.rows+1,'the larger writing font renders after reload');
    assert.ok(first.count>12 && first.last-first.first+1===first.count,'one contiguous visual line is marked');
    assert.ok(enlarged.center>=box.y+first.first && enlarged.center<=box.y+first.last,'the band includes the caret line glyphs');
    await key('ArrowDown','ArrowDown',40);
    const wrapped=await paper();
    assert.ok(wrapped.first>first.last && wrapped.first-first.first<=first.count+4,'Down marks the next wrapped line within the paragraph');
    await key('ArrowRight','ArrowRight',39,8);assert.equal((await paper()).count,0,'nonempty selection hides the marker');
    await home();await click(...toolsTargets(1100,760).open);
    assert.equal((await paper()).count,0,'the manuscript marker disappears when tools own focus');
    await key('Escape','Escape',27);await home();
    await toggleParagraph();
    const bright=await paper();
    assert.ok(first.green>0 && bright.green>first.green+30,'restored paragraph focus dims the other paragraph');
    await toggleParagraph();await toggleTypewriter();
    await persisted({...wanted,typewriter:true});
    await reload();await activeArticle(title);await home();
    const lower=await paper(),center=box.y+(lower.first+lower.last)/2,lowerTarget=box.y+box.h*2/3;
    assert.ok(lower.count>0 && Math.abs(center-lowerTarget)<18,'reactivating typewriter restores the lower line position across reloads');
    await screenshot('browser-writing-appearance-dark.png');
    const styled=await exported('appearance-styled');
    assert.deepEqual(styled,plain,'real JSON and HTML downloads are byte-identical across the two writing appearances');
    assert.ok(styled.html.includes('潮汐 TIDE'));
    assert.deepEqual(JSON.parse(styled.json).content,draft.content);
    assert.equal(await raw(path),source,'changing display preferences leaves exact manuscript bytes intact');
    assert.equal(await durable(path),source);
    await key('f','KeyF',70,10);await click(48,22); // Focus, Writing Options
    await click(100,45+6.5*44); // Current Line Marker
    await key('Escape','Escape',27);await key('Escape','Escape',27);
    await persisted({lineMarker:false});
    assert.equal((await paper()).count,0,'turning the marker off clears the active line');
    await toggleTypewriter();await toggleParagraph();await chooseTool('theme');await key('0','Digit0',48,2);
    await persisted({dark:false,fontPoints:20,typewriter:false,typewriterBand:1,paragraphFocus:false,lineMarker:false});
    await reload();await activeArticle(title);
    const reset=await paper();
    assert.ok(reset.lightPaper>.5 && reset.count===0,'light paper and disabled marker return after reload');
    proof.appearance={fontRows:[baseInk.rows,enlarged.rows],firstBand:[first.first,first.last],wrappedBand:[wrapped.first,wrapped.last],
        lowerCenter:center,lowerTarget,greenWithParagraphFocus:first.green,greenWithoutParagraphFocus:bright.green};
    pass('Real IndexedDB reloads restore dark paper, font, paragraph dimming, current visual line and lower typewriter position while downloads retain only manuscript content');
}
