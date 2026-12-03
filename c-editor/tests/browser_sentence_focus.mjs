import assert from 'node:assert/strict';

export async function checkSentenceFocus({cdp,evaluate,rendered,reload,activeArticle,until,key,tap,chooseTool,durable,raw,screenshot,pass,proof}){
    const prefs='/notes/.notelab-recovery/appearance.json',relative='.notelab-restored/sentence-focus';
    const title='海堤值守日志',root='/notes/'+relative,path=root+'/'+title+'.json';
    const colors=[[237,68,80],[53,220,101],[230,181,55],[80,158,230],[178,112,209]];
    const labels=['潮起。','桥头','的灯亮了。','晚班船沿着旧港缓缓驶过，水手依次读出了河堤各处刻度和岸边木桩上的潮线，等最后一艘船绕过弯角才轻轻敲响钟声！','外湾风平浪静。'];
    const run=i=>({type:'text',text:labels[i],marks:[{type:'textStyle',attrs:{color:'#'+colors[i].map(n=>n.toString(16).padStart(2,'0')).join('')}}]});
    const source=JSON.stringify({type:'doc',content:[{type:'paragraph',content:[0,1,2,3].map(run)},{type:'paragraph',content:[run(4)]}]});
    const metrics=(width,height,mobile)=>cdp('Emulation.setDeviceMetricsOverride',{width,height,deviceScaleFactor:1,mobile});
    await cdp('Emulation.setTouchEmulationEnabled',{enabled:false});await metrics(1100,760,false);
    await evaluate(`new Promise((r,j)=>{FS.mkdirTree(${JSON.stringify(root)});FS.writeFile(${JSON.stringify(path)},${JSON.stringify(source)});
        FS.writeFile('/notes/.notelab-recovery/active.txt',${JSON.stringify(relative)});FS.syncfs(false,e=>e?j(e):r());})`);
    await reload();await activeArticle(title);
    const settings=async()=>JSON.parse(await durable(prefs))||{};
    async function saved(want){await until(async()=>{const v=await settings();return Object.entries(want).every(([k,x])=>v[k]===x);},'appearance persists '+JSON.stringify(want));}
    const initial=await settings(),home=()=>key('Home','Home',36,2);
    const sentence=()=>chooseTool('sentenceFocus'),paragraph=()=>key('F8','F8',119,8);
    if(!initial.dark)await chooseTool('theme');
    if(initial.sentenceFocus)await sentence();
    if(initial.paragraphFocus)await paragraph();
    if(initial.lineMarker)await chooseTool('lineMarker');
    await home();
    // Each run has its own ink color. Blending it toward the dark paper
    // preserves its RGB direction while reducing its contrast.
    const ink=async()=>{
        await rendered();
        const box=await evaluate(`(()=>{const b=canvas.getBoundingClientRect(),a=Module.editorInputArea,k=b.width/canvas.width,l=b.height/canvas.height;
            return {x:b.x+a.x*k,y:b.y+a.y*l,width:a.w*k,height:a.h*l,scale:1};})()`);
        const {data}=await cdp('Page.captureScreenshot',{clip:box});
        return evaluate(`(async()=>{
            const bitmap=await createImageBitmap(await(await fetch('data:image/png;base64,'+${JSON.stringify(data)})).blob());
            const canvas=new OffscreenCanvas(bitmap.width,bitmap.height),ctx=canvas.getContext('2d');ctx.drawImage(bitmap,0,0);bitmap.close();
            const {data:rgba,width}=ctx.getImageData(0,0,canvas.width,canvas.height);
            const paper=[27,32,38],colors=${JSON.stringify(colors)},dirs=colors.map(c=>c.map((n,i)=>n-paper[i]));
            const norms=dirs.map(d=>Math.hypot(...d)),peaks=colors.map(()=>0),rows=colors.map(()=>[null,null]);
            const brightPixels=colors.map(()=>0);
            for(let i=0;i<rgba.length;i+=4){
                const r=rgba[i]-paper[0],g=rgba[i+1]-paper[1],b=rgba[i+2]-paper[2],mag=Math.hypot(r,g,b);
                if(mag<40)continue;
                for(let j=0;j<dirs.length;j++){
                    const d=dirs[j],dot=(d[0]*r+d[1]*g+d[2]*b)/(mag*norms[j]);if(dot<.996)continue;
                    const strength=mag/norms[j];
                    peaks[j]=Math.max(peaks[j],strength);
                    if(strength>.88)brightPixels[j]++;
                    const y=Math.floor(i/(4*width));if(rows[j][0]===null)rows[j][0]=y;rows[j][1]=y;
                }
            }
            return {peaks:peaks.map(n=>Math.round(n*100)/100),rows,brightPixels};
        })()`);
    };
    async function place(letters){await home();for(let i=0;i<letters;i++)await key('ArrowRight','ArrowRight',39);}
    const base=await ink();assert.ok(base.peaks.every(n=>n>.9),'five colored glyph samples on the paper');
    assert.ok(Math.abs(base.rows[0][0]-base.rows[1][0])<6 && base.rows[3][1]-base.rows[3][0]>36,'two sentences share a line and the third wraps');
    async function expect(normal,label,partial=[]){
        const actual=await ink();
        for(const [i,value] of actual.peaks.entries()){
            if(normal[i]===null)continue;
            const ratio=value/base.peaks[i];
            assert.ok(normal[i]?ratio>.88:ratio>.22&&ratio<.78,label+' '+JSON.stringify(actual.peaks));
            if(normal[i]&&!partial.includes(i)){
                assert.ok(actual.brightPixels[i]>base.brightPixels[i]*.87,label+' keeps the full glyph run '+i);
            }
        }
        return actual.peaks;
    }
    await sentence();await saved({sentenceFocus:true,paragraphFocus:false});
    const first=await expect([1,0,0,0,0],'first sentence');
    const secondPosition=labels[0].length+labels[1].length+1;
    await place(secondPosition);
    const middle=await expect([0,1,1,0,0],'two differently formatted halves of sentence two');
    await key('ArrowRight','ArrowRight',39,8);
    await expect([1,1,null,1,1],'real nonempty selection restores the surrounding glyphs');
    await place(secondPosition);
    await cdp('Input.imeSetComposition',{text:'。新',selectionStart:2,selectionEnd:2});await rendered();
    // The inserted stop divides the amber run itself. Only the portion after
    // the composition cursor's sentence boundary should remain bright.
    const preedit=await expect([0,0,1,0,0],'preedit punctuation splits at the temporary composition cursor',[2]);
    assert.equal(await durable(path),source);
    await cdp('Input.imeSetComposition',{text:'',selectionStart:0,selectionEnd:0});await rendered();
    await expect([0,1,1,0,0],'cancelling preedit restores the original sentence');
    await place(labels[0].length+labels[1].length+labels[2].length+2);
    const wrapped=await expect([0,0,0,1,0],'whole wrapped sentence');
    await key('End','End',35,2);const last=await expect([0,0,0,0,1],'separate paragraph');
    await home();await paragraph();await saved({sentenceFocus:false,paragraphFocus:true});
    await expect([1,1,1,1,0],'paragraph focus replaces sentence focus');
    await sentence();await chooseTool('lineMarker');await saved({sentenceFocus:true,paragraphFocus:false,lineMarker:true});
    await reload();await activeArticle(title);await home();
    await expect([1,0,0,0,0],'reopened preferences and independent line marker');
    await screenshot('browser-sentence-focus.png');assert.equal(await raw(path),source);assert.equal(await durable(path),source);
    await metrics(320,640,true);await cdp('Emulation.setTouchEmulationEnabled',{enabled:true,maxTouchPoints:2});
    await key('f','KeyF',70,10);await tap(48,22);await screenshot('browser-sentence-focus-phone.png');
    await tap(100,45+9.5*44);await saved({sentenceFocus:false,paragraphFocus:false,lineMarker:true});
    await key('Escape','Escape',27);await key('Escape','Escape',27);
    await cdp('Emulation.setTouchEmulationEnabled',{enabled:false});await metrics(1100,760,false);
    if(!initial.lineMarker)await chooseTool('lineMarker');
    if(!initial.dark)await chooseTool('theme');
    proof.sentenceFocus={reference:base.peaks,first,middle,wrapped,last,preedit,firstBaseline:base.rows[0],wrappedLines:base.rows[3]};
    pass('Sentence focus follows same-line and wrapped sentences, updates during IME preedit, yields to selection and paragraph focus, and survives reload with the line marker');
}
