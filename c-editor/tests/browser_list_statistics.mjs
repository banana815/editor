import assert from 'node:assert/strict';

// Calibrate against the ten digits actually drawn in the first article title.
// The statistics panel uses the same bundled UI font on every platform.
async function paintedNumbers(cdp,evaluate,width,calibrate=false) {
    const {data}=await cdp('Page.captureScreenshot');
    return evaluate(`(async()=>{
        const picture=await createImageBitmap(await(await fetch('data:image/png;base64,'+${JSON.stringify(data)})).blob());
        const canvas=new OffscreenCanvas(picture.width,picture.height),ctx=canvas.getContext('2d');
        ctx.drawImage(picture,0,0);picture.close();
        const {data:p,width:w,height:h}=ctx.getImageData(0,0,canvas.width,canvas.height);
        const ink=(x,y)=>p[(y*w+x)*4+1]<135;
        function glyphs(x,y,right,bottom){
            const letters=[];
            for(let start=x;start<right;){
                const column=k=>{for(let row=y;row<bottom;row++)if(ink(k,row))return true;return false;};
                if(!column(start)){start++;continue;}
                let end=start+1;while(end<right&&column(end))end++;
                let top=bottom,last=y;
                for(let j=y;j<bottom;j++)for(let k=start;k<end;k++)if(ink(k,j)){top=Math.min(top,j);last=Math.max(last,j);}
                let bits='';
                for(let j=0;j<16;j++)for(let k=0;k<10;k++)
                    bits+=ink(start+Math.floor((k+.5)*(end-start)/10),top+Math.floor((j+.5)*(last-top+1)/16))?'1':'0';
                letters.push(bits);start=end;
            }
            return letters;
        }
        if(${calibrate})return glyphs(18,99,176,123).slice(0,10);
        const narrow=${width}<500,left=narrow?22:288,right=narrow?298:812,top=narrow?168:228;
        const bands=[];
        for(let y=top;y<h;y++){
            const i=(y*w+Math.floor((left+right)/2))*4;
            if(p[i]===214 && p[i+1]===223 && p[i+2]===216)bands.push(y);
        }
        const rows=bands.filter(y=>bands.includes(y+40)||bands.includes(y-40)).slice(0,5);
        return rows.map(y=>glyphs(right-88,y+5,right-4,y+35));
    })()`);
}

export async function checkListStatistics({cdp,evaluate,rendered,reload,activeArticle,until,key,click,tap,chooseTool,submit,screenshot,pass,proof}) {
    const relative='.notelab-restored/metrics',root='/notes/'+relative,active='0123456789 海岸手记';
    const folder='沿岸',large='测站',tag='核稿',material='04 船志',bodyBad='05 断页',materialBad='02 破损附件';
    const largePrefix='远岸测站 ';
    const doc=lines=>JSON.stringify({type:'doc',content:lines.map(text=>({type:'paragraph',content:[{type:'text',text}]}))});
    const make=(name,lines,changes={})=>[name+'.json',Array.isArray(lines)?doc(lines):lines,
        {folder,tags:tag,status:1,...changes}];
    const articles=[make(active,['北岸 Coastal log','测 潮']),make('03 风向',['The tide returns.','风']),
        make(material,['Harbour notes','旧船.'],{material:true}),make(bodyBad,'bad\0file'),make(materialBad,'bad\0file',{material:true}),
        make('06 江口',['excluded'],{folder:'上游',material:true}),make('07 手稿',['excluded'],{tags:'复核'}),
        make('08 校样',['excluded'],{status:2})];
    for(let i=0;i<160;i++)articles.push(make(largePrefix+String(i+1).padStart(3,'0'),['潮 位'],{folder:large}));
    const catalog={version:1,folders:[folder,large],articles:Object.fromEntries(articles.map(([name,,v])=>[name,v]))};
    await cdp('Emulation.setDeviceMetricsOverride',{width:1100,height:760,deviceScaleFactor:1,mobile:false});
    await cdp('Emulation.setTouchEmulationEnabled',{enabled:false});
    await evaluate(`new Promise((r,j)=>{FS.mkdirTree(${JSON.stringify(root+'/.notelab-writing')});
        for(const [name,value] of ${JSON.stringify(articles.map(([name,value])=>[name,value]))})FS.writeFile(${JSON.stringify(root+'/')}+name,value);
        FS.writeFile(${JSON.stringify(root+'/.notelab-writing/catalog.json')},${JSON.stringify(JSON.stringify(catalog))});
        FS.writeFile('/notes/.notelab-recovery/active.txt',${JSON.stringify(relative)});FS.syncfs(false,e=>e?j(e):r());
    })`);
    await reload();await activeArticle(active);
    const digits=await paintedNumbers(cdp,evaluate,1100,true);
    assert.equal(new Set(digits).size,10,'all ten distinct bundled font digits are visible');
    const manager=()=>key('m','KeyM',77,10),escape=()=>key('Escape','Escape',27);
    const selectFolder=async row=>{await manager();await click(650,350);await click(200,102+64*row);};
    // The catalog includes the implicit 上游 folder before 沿岸 and 测站.
    await selectFolder(2);await manager();await click(200,410);await submit(tag);
    await click(650,410);await click(650,410);await escape();
    await key('Home','Home',36,2);await key('ArrowRight','ArrowRight',39,8);await key('ArrowRight','ArrowRight',39,8);
    const selection=()=>evaluate(`(()=>{const data=new DataTransfer();
        document.activeElement.dispatchEvent(new ClipboardEvent('copy',{clipboardData:data,bubbles:true,cancelable:true}));
        return data.getData('text/plain');})()`);
    assert.equal(await selection(),'北岸');
    const displayed=phrase=>evaluate(`(()=>{const target=new TextEncoder().encode(${JSON.stringify(phrase)}+'\\0');
        for(let i=HEAPU8.indexOf(target[0]);i>=0;i=HEAPU8.indexOf(target[0],i+1))if(target.every((b,j)=>HEAPU8[i+j]===b))return true;
        return false;})()`);
    async function report(values,checked,skipped,bad,width=1100) {
        const status='已检查 '+checked+' / '+checked+' 篇 · 已跳过 '+skipped+' 篇';
        await until(()=>displayed(status),'completed statistics status '+status);
        if(bad)await until(()=>displayed('跳过示例：'+bad+'.json · 含二进制内容'),'displayed skipped example '+bad);
        // Read all five right-aligned numbers directly from Chromium's pixels.
        const painted=await until(async()=>{
            const rows=await paintedNumbers(cdp,evaluate,width);
            if(rows.length!==5)return false;
            const numbers=rows.map((row,i)=>{
                const len=String(values[i]).length;
                if(row.length<len || (i>0&&i<4&&row.length!==len))return NaN;
                return Number(row.slice(0,len).map(glyph=>{
                    const scores=digits.map(d=>Array.from(glyph).reduce((n,bit,j)=>n+(bit!==d[j]),0));
                    const best=Math.min(...scores);return best<=32?scores.indexOf(best):'?';
                }).join(''));
            });
            if(numbers.some((n,i)=>n!==values[i]))throw Error('screen reads '+numbers.join(', '));
            return numbers;
        },'painted [articles, characters, words, paragraphs, minutes] '+values);
        return painted;
    }
    await chooseTool('listStats');
    const defaultTotals=await report([2,30,10,4,1],5,1,bodyBad);
    const exampleInk=async()=>(await cdp('Page.captureScreenshot',{clip:{x:288,y:507,width:430,height:25,scale:1}})).data;
    const textError=await exampleInk();
    assert.equal(await displayed('跳过示例：'+materialBad+'.json · 含二进制内容'),false,'text-only errors exclude broken material');
    await click(605,562);const combined=await report([3,45,14,6,1],5,2,materialBad);
    const mixedError=await exampleInk();assert.notEqual(mixedError,textError,'including materials shows a different failed filename');
    const rewritten=doc(['Harbour notes','旧船.','sea '.repeat(200).trim()]);
    await evaluate(`FS.writeFile(${JSON.stringify(root+'/'+material+'.json')},${JSON.stringify(rewritten)});true`);
    await click(763,562);
    const refreshed=await report([3,645,214,7,2],5,2,materialBad);
    await screenshot('browser-writing-list-statistics.png');
    await click(390,562);await report(defaultTotals,5,1,bodyBad);
    assert.equal(await exampleInk(),textError,'text-only mode restores the original visible error example');
    await escape();assert.equal(await selection(),'北岸','closing statistics returns editing to the original selection');
    await manager();await click(750,530);await escape();
    await chooseTool('listStats');await click(605,562);await report(defaultTotals,3,1,bodyBad);await escape();
    pass('The displayed list statistics combine all active filters, aggregate reading time across texts, separate skipped source materials and refresh the selected totals');

    await manager();await click(200,470);await escape();await selectFolder(3);
    await evaluate(`(()=>{window.metricsReads=[];const open=FS.open;
        FS.open=function(...args){const stream=open.apply(this,args);if(stream.path.startsWith(${JSON.stringify(root+'/'+largePrefix)}))metricsReads.push(stream.path);return stream;};
        window.stopMetricsReads=()=>{FS.open=open;};})()`);
    try {
        await chooseTool('listStats');await until(()=>evaluate('metricsReads.length>0'),'160-article scan begins');
        await escape();const stopped=await evaluate('new Set(metricsReads).size');assert.ok(stopped>0 && stopped<160);
        await rendered();await rendered();assert.equal(await evaluate('new Set(metricsReads).size'),stopped,'Escape stops opening articles');
        assert.equal(await selection(),'北岸');
        await evaluate('metricsReads=[]');await chooseTool('listStats');
        await until(()=>evaluate('new Set(metricsReads).size===160'),'reopened panel reaches every station');
        await report([160,320,320,160,2],160,0);
        await cdp('Emulation.setDeviceMetricsOverride',{width:320,height:640,deviceScaleFactor:1,mobile:true});
        await cdp('Emulation.setTouchEmulationEnabled',{enabled:true,maxTouchPoints:2});await rendered();
        await report([160,320,320,160,2],160,0,null,320);
        await screenshot('browser-writing-list-statistics-phone.png');
        await tap(267,138);await activeArticle(active);
        assert.equal(await selection(),'北岸');
        proof.listStatistics={defaultTotals,combined,refreshed,readBeforeCancel:stopped,completeArticles:160};
        pass('Escape stops a 160-article scan, reopening reaches every file, and the 320-point statistics sheet displays all five figures and returns to the manuscript selection');
    } finally {await evaluate('stopMetricsReads();delete window.stopMetricsReads;delete window.metricsReads');}
}
