import assert from 'node:assert/strict';
import {timedTouchTap} from './browser_touch_timing.mjs';
import {isDeepStrictEqual} from 'node:util';

export async function checkOutlineSections({cdp,evaluate,rendered,reload,until,key,click,tap,durable,raw,screenshot,pass,proof}) {
    const relative='.notelab-restored/outline-sections',root='/notes/'+relative,title='港口调查提纲',path=root+'/'+title+'.json';
    const block=(type,text,attrs)=>({type,...(attrs?{attrs}:{}),content:[{type:'text',text}]});
    const h=(level,text)=>block('heading',text,{level}),p=text=>block('paragraph',text);
    const opening=[h(1,'旧港调查'),p('上卷导读。')],tide=[h(2,'潮位'),p('退潮露出石阶。'),h(3,'测量手记'),p('下一格为三寸。')];
    const docks=[h(2,'泊位'),p('九号泊位现已空闲。')],end=[h(1,'返航'),p('带走海图。')];
    const source={type:'doc',attrs:{survey:'harbour-outline'},content:[...opening,...tide,...docks,...end]};
    const lines=nodes=>nodes.map(n=>n.content.map(s=>s.text).join(''));
    const clipboard=()=>evaluate(`(()=>{const dt=new DataTransfer();
        document.activeElement.dispatchEvent(new ClipboardEvent('copy',{clipboardData:dt,bubbles:true,cancelable:true}));return dt.getData('text/plain');})()`);
    const expectSelected=async nodes=>assert.deepEqual((await clipboard()).trimEnd().split('\n'),lines(nodes));
    async function savedOrder(nodes,label) {
        await until(async()=>{const b=await durable(path);if(!b)return false;
            const d=JSON.parse(b);return d.attrs.survey===source.attrs.survey&&isDeepStrictEqual(d.content,nodes);},label);
        assert.deepEqual(JSON.parse(await raw(path)).content,nodes);
    }
    const writer=()=>evaluate("document.activeElement.id==='editor-input'");
    const outline=()=>key('o','KeyO',79,10);
    const outlineActive=()=>evaluate("document.activeElement===canvas");
    async function keyboardOutline(){
        for(let i=0;i<2&&!(await outlineActive());i++)await outline();
        assert.ok(await outlineActive(),'outline owns the keyboard');
        await key('Home','Home',36);
    }
    await cdp('Emulation.setTouchEmulationEnabled',{enabled:false});
    const metrics=(width,height,mobile)=>cdp('Emulation.setDeviceMetricsOverride',{width,height,deviceScaleFactor:1,mobile});
    await metrics(1100,760,false);
    await evaluate(`new Promise((r,j)=>{FS.mkdirTree(${JSON.stringify(root)});
        FS.writeFile(${JSON.stringify(path)},${JSON.stringify(JSON.stringify(source))});
        FS.writeFile('/notes/.notelab-recovery/active.txt',${JSON.stringify(relative)});FS.syncfs(false,e=>e?j(e):r());})`);
    await reload();await until(()=>evaluate(`document.title===${JSON.stringify(title+'.json — Note Lab')}`),'loaded outline fixture');

    await keyboardOutline();await key('ArrowDown','ArrowDown',40);await key('ArrowLeft','ArrowLeft',37);
    await key('Enter','Enter',13,8);assert.ok(await writer());await expectSelected(tide);
    await key('Home','Home',36,2);await click(200,74);await expectSelected([...opening,...tide,...docks]);
    await screenshot('browser-outline-select-section.png');
    await cdp('Input.insertText',{text:'即时输入'});await rendered();
    await savedOrder([h(1,'即时输入'),...end],'typing after the header click replaces the selected chapter and retains the next one');
    assert.ok(await writer());await key('z','KeyZ',90,2);
    await savedOrder(source.content,'one undo restores the selected chapter after typing');
    await keyboardOutline();await key('ArrowDown','ArrowDown',40);
    await key('ArrowUp','ArrowUp',38,1);assert.deepEqual(JSON.parse(await raw(path)),source,'first H2 cannot move out of its parent');
    await key('ArrowDown','ArrowDown',40,1);const swapped=[...opening,...docks,...tide,...end];
    await savedOrder(swapped,'keyboard reorder moves H2 with all its H3 content');
    assert.ok(await outlineActive(),'keyboard stays on the reordered heading');await key('ArrowUp','ArrowUp',38,1);
    await savedOrder(source.content,'same selected H2 moves back');await key('Escape','Escape',27);assert.ok(await writer());
    await key('z','KeyZ',90,2);await savedOrder(swapped,'one undo restores the previous complete sibling order');
    await key('z','KeyZ',90,10);await savedOrder(source.content,'one redo reapplies the complete sibling order');

    const suffix=' 复核。';
    await key('End','End',35,2);
    await evaluate(`window.originalOutlineSync=FS.syncfs;window.finishOutlineSave=null;FS.syncfs=function(populate,done){
        if(populate)return originalOutlineSync.call(FS,populate,done);
        window.finishOutlineSave=()=>{FS.syncfs=originalOutlineSync;originalOutlineSync.call(FS,false,done);};};true`);
    await cdp('Input.insertText',{text:suffix});await rendered();
    await until(()=>evaluate('!!window.finishOutlineSave&&Module.editorPersistencePending'),'held actual draft write');
    const edited=await until(async()=>{const nodes=JSON.parse(await raw(path)).content;
        return lines(nodes).at(-1)===lines(end).at(-1)+suffix&&nodes;},'edited paragraph prepared for persistence');
    assert.deepEqual(edited.slice(0,-1),source.content.slice(0,-1));const changedEnd=edited.slice(-end.length);
    await keyboardOutline();await key('ArrowLeft','ArrowLeft',37);
    const pointer=(type,y)=>cdp('Input.dispatchMouseEvent',{type,x:222,y,...(type==='mouseMoved'?{buttons:1}:{button:'left',clickCount:1})});
    await pointer('mousePressed',118);await pointer('mouseMoved',145);await pointer('mouseMoved',176);await rendered();
    await evaluate('finishOutlineSave();true');
    await savedOrder([...opening,...tide,...docks,...changedEnd],'IndexedDB commits the edit while an outline drag remains pressed');
    await until(()=>evaluate('!Module.editorPersistencePending&&!Module.editorUnsaved'),'saved event delivered to the editor before drop');
    await pointer('mouseReleased',176);await rendered();
    await savedOrder([...changedEnd,...opening,...tide,...docks],'dropping after the save still moves the complete folded chapter');
    await screenshot('browser-outline-drag-after-save.png');
    await key('Escape','Escape',27);await key('z','KeyZ',90,2);await savedOrder([...opening,...tide,...docks,...changedEnd],'undo the drag once');

    await metrics(320,640,true);await cdp('Emulation.setTouchEmulationEnabled',{enabled:true,maxTouchPoints:2});
    await reload();await until(writer,'phone manuscript input');await key('Home','Home',36,2);
    await tap(122,24);await tap(190,120);assert.ok(await writer());await expectSelected([...opening,...tide,...docks]);
    const phoneSource=JSON.parse(await raw(path)).content,touchTaps=[];
    for(const delay of [0,650]){
        await keyboardOutline();await key('ArrowDown','ArrowDown',40);await key('ArrowLeft','ArrowLeft',37);
        await key('Escape','Escape',27);await key('Home','Home',36,2);await tap(122,24);
        assert.ok(await outlineActive(),'phone outline takes input');
        const trace=await timedTouchTap(cdp,evaluate,103,208,delay);
        await rendered();await until(writer,'tapping the H2 returns to the manuscript');
        assert.equal(await clipboard(),'','a short contact puts a caret at the heading');
        const expected=lines(phoneSource);expected[2]='校 · '+expected[2];
        await cdp('Input.insertText',{text:'校 · '});await rendered();
        await until(async()=>isDeepStrictEqual(lines(JSON.parse(await durable(path)).content),expected),
            'typing after the tap inserts at H2 and leaves its descendants intact');
        await key('z','KeyZ',90,2);await savedOrder(phoneSource,'one undo restores the heading');
        touchTaps.push({contact:Math.round(trace.up-trace.down),deliveryDelay:Math.round(trace.releaseDelay)});
    }
    await key('Home','Home',36,2);await tap(122,24);
    assert.ok(await outlineActive(),'phone outline takes input before the press');
    await cdp('Input.dispatchTouchEvent',{type:'touchStart',touchPoints:[{x:103,y:208,id:1,radiusX:2,radiusY:2,force:1}]});
    await until(writer,'held title selects the section before touch release',8000);
    await expectSelected(tide);
    await cdp('Input.dispatchTouchEvent',{type:'touchEnd',touchPoints:[]});await rendered();
    assert.ok(await writer(),'long press returns to the manuscript');await expectSelected(tide);
    await screenshot('browser-outline-section-touch.png');
    await cdp('Emulation.setTouchEmulationEnabled',{enabled:false});await metrics(1100,760,false);await rendered();
    proof.outlineSections={selected:lines(tide),keyboardOrder:lines(swapped).filter((_,i)=>swapped[i].type==='heading'),
        draggedAfterSave:true,phoneWidth:320,touchTaps};
    pass('Folded outline sections select via keyboard, header and 320-point touch; sibling moves undo and redo, and a live section drag survives the pending IndexedDB write');
}
