import assert from 'node:assert/strict';

export async function checkHeadingSearch({cdp,evaluate,rendered,reload,until,key,tap,durable,outlinePixels,screenshot,pass,proof}){
    const relative='.notelab-restored/heading-find',root='/notes/'+relative,title='航标编录',path=root+'/'+title+'.json';
    const headings=['北港','夜航灯塔','海潮','照明','刻度','深潮档案','南岸长堤测绘观测站','夜航灯塔','新潮','迷雾','远岸','深潮校本'];
    const p=text=>({type:'paragraph',content:[{type:'text',text}]});
    const content=[];
    for(let i=0;i<headings.length;i++){
        content.push({type:'heading',attrs:{level:i%6+1},content:[{type:'text',text:headings[i]}]},p('航标 '+(i+1)+' 的现场记录。'));
    }
    for(let i=0;i<45;i++){
        const next=p('河口观察 '+(i+1)+' · 低潮时绕开石阶。');
        if(i===22)next.content[0].marks=[{type:'textStyle',attrs:{color:'#b40040'}}];
        content.push(next);
    }
    content.push(p('原稿末尾仍有原句'));
    const source=JSON.stringify({type:'doc',attrs:{ledger:true},content});
    const metrics=(width,height,mobile)=>cdp('Emulation.setDeviceMetricsOverride',{width,height,deviceScaleFactor:1,mobile});
    await cdp('Emulation.setTouchEmulationEnabled',{enabled:false});await metrics(1100,760,false);
    await evaluate(`new Promise((r,j)=>{FS.mkdirTree(${JSON.stringify(root)});FS.writeFile(${JSON.stringify(path)},${JSON.stringify(source)});
        FS.writeFile('/notes/.notelab-recovery/active.txt',${JSON.stringify(relative)});FS.syncfs(false,e=>e?j(e):r());})`);
    const active=()=>evaluate('document.activeElement.id'),writer=()=>until(()=>evaluate("document.activeElement.id==='editor-input'&&Module.editorInputArea.h>90"),'manuscript has input');
    const esc=()=>key('Escape','Escape',27),enter=()=>key('Enter','Enter',13),down=()=>key('ArrowDown','ArrowDown',40);
    const copied=()=>evaluate(`(()=>{const d=new DataTransfer();document.activeElement.dispatchEvent(new ClipboardEvent('copy',{clipboardData:d,bubbles:true,cancelable:true}));return d.getData('text/plain');})()`);
    const field=()=>until(()=>evaluate(`(()=>{const a=Module.editorInputArea,b=canvas.getBoundingClientRect();const x=b.width/canvas.width,y=b.height/canvas.height;
        return document.activeElement.id==='editor-input'&&a.h*y<75&&{x:b.x+a.x*x,y:b.y+a.y*y,w:a.w*x,h:a.h*y};})()`),'heading query owns the input');
    async function outline(){
        for(let i=0;i<2&&await active()!=='canvas';i++)await key('o','KeyO',79,10);
        assert.equal(await active(),'canvas');
    }
    async function find(modifiers=2){await outline();await key('f','KeyF',70,modifiers);await field();}
    async function type(value){await key('a','KeyA',65,2);await cdp('Input.insertText',{text:value});await rendered();return field();}
    const bodyHeadings=d=>d.content.filter(n=>n.type==='heading').map(n=>n.content.map(s=>s.text).join(''));
    async function verifyJump(index){
        const changed=headings.map((h,i)=>i===index?'核 · '+h:h);
        assert.equal(await durable(path),source,'navigation alone preserves manuscript bytes');
        await cdp('Input.insertText',{text:'核 · '});await rendered();
        await until(async()=>{const doc=JSON.parse(await durable(path));assert.deepEqual(bodyHeadings(doc),changed);return true;},'typing at matching H'+(index%6+1));
        await key('z','KeyZ',90,2);await until(async()=>(await durable(path))===source,'one undo restores the exact manuscript');
    }
    await reload();await writer();await key('End','End',35,2);await key('ArrowLeft','ArrowLeft',37,8);await key('ArrowLeft','ArrowLeft',37,8);
    assert.equal(await copied(),'原句');
    let mark=(await outlinePixels()).line;
    for(let i=0;i<32&&mark===null;i++){await cdp('Input.dispatchMouseEvent',{type:'mouseWheel',x:700,y:425,deltaX:0,deltaY:-165});await rendered();mark=(await outlinePixels()).line;}
    assert.notEqual(mark,null);
    await outline();await key('Home','Home',36);await key('ArrowLeft','ArrowLeft',37);await down();
    const sidebar=async()=>(await cdp('Page.captureScreenshot',{clip:{x:0,y:96,width:234,height:300,scale:1}})).data;
    const before=await sidebar();await find();await type('深 潮');await esc();
    assert.equal(await active(),'canvas');assert.equal(await sidebar(),before,'Escape restores folded rows, highlight and sidebar viewport');
    await esc();await writer();assert.equal(await copied(),'原句');assert.equal((await outlinePixels()).line,mark);

    // The empty query traverses even H6 inside the folded first H1.
    await find();await key('PageUp','PageUp',33);await key('PageUp','PageUp',33);for(let i=0;i<5;i++)await down();await enter();await writer();await verifyJump(5);
    await find(4);await type('塔 夜');await enter();await field();
    const q=await type('夜 塔');await screenshot('browser-heading-search-duplicates.png');
    const {data}=await cdp('Page.captureScreenshot');
    const subtitleWidths=await evaluate(`(async()=>{const b=await createImageBitmap(await(await fetch('data:image/png;base64,'+${JSON.stringify(data)})).blob());
            const c=new OffscreenCanvas(b.width,b.height),ctx=c.getContext('2d');ctx.drawImage(b,0,0);b.close();const px=ctx.getImageData(0,0,c.width,c.height).data;
            const x0=Math.round(${q.x}-20),top=Math.round(${q.y+q.h}+35),right=Math.min(x0+430,c.width);
            return [0,1].map(row=>{let last=x0;
                for(let y=top+row*44+23;y<top+row*44+40;y++)for(let x=x0;x<right;x++){
                    const i=4*(y*c.width+x);if(px[i+1]<145)last=Math.max(x,last);
                }return last-x0;});})()`);
    assert.ok(subtitleWidths[0]>10&&subtitleWidths[1]>subtitleWidths[0]+35,'two identical titles visibly show different-length parent descriptions: '+subtitleWidths);
    await down();await enter();await writer();await verifyJump(7);
    await metrics(320,640,true);await cdp('Emulation.setTouchEmulationEnabled',{enabled:true,maxTouchPoints:2});await reload();await writer();
    await tap(122,24);await tap(126,120);await field();const mobile=await type('深 校');
    await screenshot('browser-heading-search-phone.png');await tap(mobile.x+16,mobile.y+mobile.h+57);
    await writer();await verifyJump(11);
    await cdp('Emulation.setTouchEmulationEnabled',{enabled:false});await metrics(1100,760,false);await rendered();
    proof.headingSearch={headingLevels:6,defaultJump:headings[5],duplicateParentWidth:subtitleWidths,phoneJump:headings[11],readingY:mark};
    pass('Heading search includes folded levels, distinguishes duplicate titles by parent, restores selection and reading on Escape, and opens an ordered-fragment match by touch');
}
