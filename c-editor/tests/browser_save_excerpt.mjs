import assert from 'node:assert/strict';

export async function checkSaveExcerpt({cdp,evaluate,reload,rendered,activeArticle,pickArticle,until,key,chooseTool,submit,promptReady,
    raw,durable,paintedInk,screenshot,proof,pass}) {
    const relative='.notelab-restored/excerpt-check',root='/notes/'+relative,sourceName='01 旧港手记';
    const conflict='02 已有稿',newName='退潮时的摘记',sourcePath=root+'/'+sourceName+'.json',newPath=root+'/'+newName+'.json';
    const meta=root+'/.notelab-writing/catalog.json',positions=root+'/.notelab-recovery/positions.json';
    const folder='田野采访',tags='潮汐,港口',synopsis='编辑批注留在原稿。';
    const link='https://example.invalid/harbour/map';
    const span=(text,mark)=>({type:'text',text,...(mark?{marks:[mark]}:{})});
    const para=(...content)=>({type:'paragraph',content});
    const selected=[span('退潮',{type:'bold'}),span(' Low tide',{type:'italic'}),span(' 海图',{type:'link',attrs:{href:link}})];
    const phrase=selected.map(s=>s.text).join('');
    const paragraphs=Array.from({length:52},(_,i)=>i===28?
        para(span('三号码头 · 沿岸标尺',{type:'textStyle',attrs:{color:'#b40040'}})):
        para(span('第 '+(i+1)+' 站，渡船绕过码头，停在下游的回水湾。')));
    // Keep an unselected prefix in the very same rich paragraph.
    paragraphs.push(para(span('本段前文留在原稿。'),...selected));
    const attrs={citationProfile:'ieee',citationLocale:'en-US',private:'留在田野记录里的作者注'};
    const source=JSON.stringify({type:'doc',attrs,content:paragraphs});
    const existing=JSON.stringify({type:'doc',content:[para(span('已有稿件独立保留。'))]});
    const info={folder,tags,material:true,synopsis,goal:800,goalUnit:'words',status:2,pinned:true};
    const catalog={version:1,folders:[folder],articles:{[sourceName+'.json']:info}};
    await cdp('Emulation.setDeviceMetricsOverride',{width:1100,height:760,deviceScaleFactor:1,mobile:false});
    await cdp('Emulation.setTouchEmulationEnabled',{enabled:false});
    await evaluate(`new Promise((r,j)=>{FS.mkdirTree(${JSON.stringify(root+'/.notelab-writing')});
        FS.writeFile(${JSON.stringify(sourcePath)},${JSON.stringify(source)});
        FS.writeFile(${JSON.stringify(root+'/'+conflict+'.json')},${JSON.stringify(existing)});
        FS.writeFile(${JSON.stringify(meta)},${JSON.stringify(JSON.stringify(catalog))});
        FS.writeFile('/notes/.notelab-recovery/active.txt',${JSON.stringify(relative)});FS.syncfs(false,e=>e?j(e):r());})`);
    await reload();await activeArticle(sourceName);
    const copied=()=>evaluate(`(()=>{const dt=new DataTransfer();
        document.activeElement.dispatchEvent(new ClipboardEvent('copy',{clipboardData:dt,bubbles:true,cancelable:true}));return dt.getData('text/plain');})()`);
    await key('End','End',35,2);
    for(const _ of phrase)await key('ArrowLeft','ArrowLeft',37,8);
    assert.equal(await copied(),phrase);
    const wheel=async deltaY=>{await cdp('Input.dispatchMouseEvent',{type:'mouseWheel',x:600,y:420,deltaX:0,deltaY});await rendered();};
    const anchor=async()=>(await paintedInk()).center;
    let before=await anchor();
    for(let tries=0;tries<30&&before===null;tries++){await wheel(-200);before=await anchor();}
    assert.notEqual(before,null);
    await until(async()=>{const p=JSON.parse(await durable(positions))?.articles?.[0];
        return p?.name===sourceName+'.json'&&p.manual&&!p.caretVisible&&Math.abs(p.highlight1-p.highlight2)===Buffer.byteLength(phrase);},
        'offscreen source selection and independent reading position reached IndexedDB');
    await chooseTool('saveExcerpt');await promptReady();await key('Escape','Escape',27);
    assert.equal(await copied(),phrase);assert.equal(await anchor(),before);
    await chooseTool('saveExcerpt');await submit(conflict+'.json');await promptReady();
    assert.equal(await durable(root+'/'+conflict+'.json'),existing);
    await submit('　 .json');await promptReady();
    assert.equal(await durable(root+'/　 .json'),null);
    await submit(newName+'.html');await promptReady();
    assert.equal(await durable(root+'/'+newName+'.html'),null);
    await screenshot('browser-writing-excerpt-retry.png');
    await submit(newName);await activeArticle(sourceName);
    const stored=await until(async()=>{const bytes=await durable(newPath);return bytes&&JSON.parse(bytes);},'new JSON manuscript reaches IndexedDB');
    assert.equal(stored.attrs.citationProfile,attrs.citationProfile);
    assert.equal(stored.attrs.citationLocale,attrs.citationLocale);
    assert.ok(!Object.hasOwn(stored.attrs,'private'));
    assert.equal(stored.content.length,1);
    const spans=stored.content[0].content;
    assert.equal(spans.map(n=>n.text).join(''),phrase);
    for(let i=0;i<selected.length;i++){
        const {text,marks}=selected[i];assert.equal(spans[i].text,text);
        assert.ok(spans[i].marks?.some(m=>m.type===marks[0].type && (m.type!=='link'||m.attrs?.href===link)));
    }
    const newInfo=await until(async()=>JSON.parse(await durable(meta))?.articles?.[newName+'.json'],'excerpt classification reaches IndexedDB');
    assert.equal(newInfo.folder,folder);assert.equal(newInfo.tags,tags);assert.equal(newInfo.material,true);
    assert.ok(!newInfo.pinned&&!newInfo.status&&!newInfo.synopsis&&!newInfo.goal&&newInfo.goalUnit!=='words');
    assert.deepEqual(JSON.parse(await durable(meta)).articles[sourceName+'.json'],info);
    assert.equal(await raw(sourcePath),source);assert.equal(await durable(sourcePath),source);
    assert.equal(await copied(),phrase);
    const after=await anchor();assert.ok(after!==null && Math.abs(after-before)<3,'successful extraction retains the reading line');
    const explicit=newName+' · 校样.json';
    await chooseTool('saveExcerpt');await submit(explicit);await activeArticle(sourceName);
    const explicitBytes=await until(()=>durable(root+'/'+explicit),'explicit JSON filename reaches IndexedDB');
    assert.deepEqual(JSON.parse(explicitBytes),stored);
    assert.equal(await durable(root+'/'+explicit+'.json'),null);
    await reload();await activeArticle(sourceName);assert.equal(await copied(),phrase);
    const reopened=await anchor();assert.ok(reopened!==null&&Math.abs(reopened-before)<3);
    const edit='原稿仍可校订。';
    await cdp('Input.insertText',{text:edit});await rendered();
    await until(async()=>JSON.parse(await durable(sourcePath)).content.at(-1).content.map(n=>n.text).join('')==='本段前文留在原稿。'+edit,
        'restored source selection remains editable independently of the excerpt');
    await pickArticle(newName);assert.deepEqual(JSON.parse(await raw(newPath)),stored);assert.deepEqual(JSON.parse(await durable(newPath)),stored);
    proof.excerpt={selected:phrase,sourceY:before,afterY:after,reloadY:reopened,marks:spans.map(s=>s.marks.map(m=>m.type))};
    pass('Saving a rich selection creates a searchable JSON draft with inherited classification, retries a name conflict, and preserves source bytes, selection and reading line across reload');
}
