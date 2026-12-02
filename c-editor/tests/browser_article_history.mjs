import assert from 'node:assert/strict';

export async function checkArticleHistory({cdp,evaluate,rendered,reload,activeArticle,pickArticle,quickField,holdPickerSaves,
    until,key,tap,chooseTool,saved,durable,paintedInk,screenshot,pass,proof}) {
    const relative='.notelab-restored/history-fieldwork',root='/notes/'+relative;
    const [a,b,c,d]=['01 渡口观察','02 清晨潮位','03 桥下录音','04 雨后灯塔'];
    const lines=['潮标露出堤岸边的一截红线，我们在涨潮前记录了它的位置。',
        '一艘小船从防波堤后驶过，沿岸的人抬起手向船工打招呼。',
        '我们在废弃码头旁量了三次水深，记下石阶上湿润的边缘。'];
    const content=text=>({type:'paragraph',content:[{type:'text',text}]});
    const selection='潮痕未平';
    const first=Array.from({length:45},(_,i)=>content('第 '+(i+1)+' 站　'+lines[i%lines.length]));
    first[25]=content('红色标尺 · 海岸记录');
    first[25].content[0].marks=[{type:'textStyle',attrs:{color:'#b40040'}}];
    first.push(content('末页校对 '+selection));
    const other=[[b,'早潮沿着石梯上升。'],[c,'桥洞里传来船桨的回声。'],[d,'午后雨停，灯塔初现。']];
    const files=[[a,first],...other.map(([name,line])=>[name,[content(line)]])]
        .map(([name,content])=>[name+'.json',JSON.stringify({type:'doc',content})]);
    await cdp('Emulation.setDeviceMetricsOverride',{width:1100,height:760,deviceScaleFactor:1,mobile:false});
    await cdp('Emulation.setTouchEmulationEnabled',{enabled:false});
    await evaluate(`new Promise((r,j)=>{FS.mkdirTree(${JSON.stringify(root)});
        for(const [name,data] of ${JSON.stringify(files)})FS.writeFile(${JSON.stringify(root+'/')}+name,data);
        FS.writeFile('/notes/.notelab-recovery/active.txt',${JSON.stringify(relative)});FS.syncfs(false,e=>e?j(e):r());
    })`);
    await reload();await activeArticle(a);
    async function page(){
        const {currentIndex,entries}=await cdp('Page.getNavigationHistory');
        return {currentIndex,entries:entries.map(({id,url})=>({id,url})),loader:(await cdp('Page.getFrameTree')).frameTree.frame.loaderId};
    }
    const initialPage=await page();
    await evaluate(`window.historyKeys=[];window.addEventListener('keydown',e=>{
        if(['BracketLeft','BracketRight'].includes(e.code))historyKeys.push([e.code,e.defaultPrevented]);
    },true)`);
    const back=(mod=2)=>key('[','BracketLeft',219,mod),forward=(mod=2)=>key(']','BracketRight',221,mod);
    const current=()=>evaluate('document.title');
    const positions=root+'/.notelab-recovery/positions.json';
    const remember=async(name,predicate=()=>true)=>until(async()=>{
        const state=JSON.parse(await durable(positions))?.articles?.[0];
        return state?.name===name+'.json' && predicate(state) && state;
    },'saved reading position for '+name);
    await key('End','End',35,2);
    for(const _ of selection)await key('ArrowLeft','ArrowLeft',37,8);
    let landmark=(await paintedInk()).center;
    for(let i=0;i<18 && landmark===null;i++){
        await cdp('Input.dispatchMouseEvent',{type:'mouseWheel',x:550,y:370,deltaX:0,deltaY:-300});await rendered();
        landmark=(await paintedInk()).center;
    }
    assert.notEqual(landmark,null);
    await remember(a,row=>row.manual && !row.caretVisible && Math.abs(row.highlight2-row.highlight1)===Buffer.byteLength(selection));
    await pickArticle(b);await pickArticle(c);
    await back();await activeArticle(b);await back(4);await activeArticle(a);
    const restoredLandmark=(await paintedInk()).center;
    assert.ok(restoredLandmark!==null && Math.abs(restoredLandmark-landmark)<3,'history restores the manually scrolled line');
    const selected=await evaluate(`(()=>{const data=new DataTransfer();
        document.activeElement.dispatchEvent(new ClipboardEvent('copy',{clipboardData:data,bubbles:true,cancelable:true}));
        return data.getData('text/plain');})()`);
    assert.equal(selected,selection,'history restores the independent offscreen selection');
    await forward(4);await activeArticle(b);await chooseTool('forward');await activeArticle(c);
    await chooseTool('back');await activeArticle(b);await pickArticle(d);
    await forward();assert.equal(await current(),d+'.json — Note Lab','opening D directly replaces the forward route to C');
    assert.deepEqual(await evaluate('historyKeys'),[['BracketLeft',true],['BracketLeft',true],['BracketRight',true],['BracketRight',true]]);
    assert.deepEqual(await page(),initialPage,'article history does not change the browser navigation stack or loader');
    pass('Ctrl and Cmd history shortcuts and Article Tools restore the independent reading line and selection, and opening a new draft discards the previous forward branch');

    const name=d+'.json',path=root+'/'+name,original=other.at(-1)[1];
    const release=()=>evaluate('FS.syncfs=originalPickerSync;finishPickerSave(true);true');
    async function editAndWait(suffix){
        await remember(d);await holdPickerSaves();
        await key('End','End',35,2);await cdp('Input.insertText',{text:suffix});await rendered();await back();
        await until(()=>evaluate('!!window.finishPickerSave && Module.editorPersistencePending'),'navigation waiting for the draft write');
        assert.equal((await current()).replace(/^\* /,''),name+' — Note Lab');
    }
    const edit=' 风从南边来。',pendingEdit=' 记录：',continued='潮位仍在上升。',later=' 近岸风力两级。';
    await editAndWait(edit);await key('Escape','Escape',27);await release();await saved(path,original+edit);
    assert.equal(await current(),name+' — Note Lab','Escape cancels the pending trip while IndexedDB still commits the draft');
    await editAndWait(pendingEdit);
    await cdp('Input.insertText',{text:continued});await rendered();await release();
    const changed=original+edit+pendingEdit+continued;
    await saved(path,changed);await activeArticle(d);
    assert.equal(await current(),name+' — Note Lab','continuing to write cancels the pending trip and preserves both edits');
    await editAndWait(later);await release();await activeArticle(b);await saved(path,changed+later);
    await cdp('Input.imeSetComposition',{text:'haian',selectionStart:5,selectionEnd:5});await rendered();
    await back();assert.equal(await current(),b+'.json — Note Lab','history never takes a manuscript IME preedit');
    assert.deepEqual(await evaluate('historyKeys.at(-1)'),['BracketLeft',false],'the Web shortcut leaves composing keys with the IME');
    await cdp('Input.imeSetComposition',{text:'',selectionStart:0,selectionEnd:0});await rendered();
    pass('History waits for real draft persistence, Escape cancels only the pending article switch, and a composing input keeps its bracket shortcut');

    await cdp('Emulation.setDeviceMetricsOverride',{width:320,height:640,deviceScaleFactor:2,mobile:true});
    await cdp('Emulation.setTouchEmulationEnabled',{enabled:true,maxTouchPoints:2});
    await until(()=>evaluate('canvas.width===640 && canvas.height===1280'),'320-point history viewport');
    const picker=async()=>{await tap(274,69);return (await quickField()).y-31;};
    let y=await picker();
    const finger=(x,y)=>({x,y,id:1,radiusX:2,radiusY:2,force:1});
    await cdp('Input.dispatchTouchEvent',{type:'touchStart',touchPoints:[finger(142,y)]});
    await cdp('Input.dispatchTouchEvent',{type:'touchMove',touchPoints:[finger(201,y)]});await rendered();
    await cdp('Input.dispatchTouchEvent',{type:'touchEnd',touchPoints:[]});await rendered();
    await quickField();assert.equal(await current(),b+'.json — Note Lab','dragging across the header never navigates');
    await tap(142,y);await activeArticle(a);
    y=await picker();await tap(142,y);await quickField();
    assert.equal(await current(),a+'.json — Note Lab','disabled Back at the first visit keeps the picker open');
    await screenshot('browser-writing-history-phone.png');
    await tap(201,y);await activeArticle(b);
    y=await picker();await tap(201,y);await activeArticle(d);
    y=await picker();await tap(201,y);await quickField();await key('Escape','Escape',27);await activeArticle(d);
    assert.deepEqual(await page(),initialPage);
    proof.history={landmark,restoredLandmark,restoredSelection:selected,finalArticle:await current(),saved:JSON.parse(await durable(path))};
    pass('The 320-point switcher exposes Back and Forward, ignores a drag across both buttons and leaves disabled endpoints open');
}
