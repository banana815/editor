import assert from 'node:assert/strict';
import {readFile,writeFile} from 'node:fs/promises';
import {join,posix} from 'node:path';

export async function checkSavedFilters({cdp,evaluate,rendered,reload,click,tap,key,chooseTool,submit,promptReady,until,durable,
    downloadDir,unzip,screenshot,build,pass,proof}){
    const relative='.notelab-restored/saved-filter-check',root='/notes/'+relative,meta=root+'/.notelab-writing/catalog.json';
    const title='0123456789 港口手记',future='02 潮汐小记',folder='A 港湾',tag='校审',preset='港湾待校',book='港湾选稿';
    const unknown={version:7,next:true},combination={version:1,folder,tag,status:1,material:1};
    const files=[
        [title,'蓝色潮线',{folder,tags:tag}],
        ['03 远方','excluded by folder',{folder:'B 山区',tags:tag}],
        ['04 摘要','excluded by tag',{folder,tags:'史料'}],
        ['05 已刊','excluded by status',{folder,tags:tag,status:2}],
        ['06 素材','excluded by material',{folder,tags:tag,material:true}]
    ];
    const catalog={version:1,folders:[folder,'B 山区'],articles:Object.fromEntries(files.map(([n,,props])=>[n+'.json',props])),savedFilters:{'未来格式':unknown}};
    const doc=t=>JSON.stringify({type:'doc',content:[{type:'paragraph',content:[{type:'text',text:t}]}]});
    const metrics=(w,h,phone)=>cdp('Emulation.setDeviceMetricsOverride',{width:w,height:h,deviceScaleFactor:1,mobile:phone});
    await cdp('Emulation.setTouchEmulationEnabled',{enabled:false});await metrics(1100,760,false);
    await evaluate(`new Promise((r,j)=>{FS.mkdirTree(${JSON.stringify(root+'/.notelab-writing')});
        for(const [name,value] of ${JSON.stringify(files.map(([n,t])=>[n+'.json',doc(t)]))})FS.writeFile(${JSON.stringify(root+'/')}+name,value);
        FS.writeFile(${JSON.stringify(meta)},${JSON.stringify(JSON.stringify(catalog))});
        FS.writeFile('/notes/.notelab-recovery/active.txt',${JSON.stringify(relative)});FS.syncfs(false,e=>e?j(e):r());})`);
    const writer=()=>until(()=>evaluate(`document.title===${JSON.stringify(title+'.json — Note Lab')} && document.activeElement.id==='editor-input'`),'source still open');
    const esc=()=>key('Escape','Escape',27),enter=()=>key('Enter','Enter',13),tab=()=>key('Tab','Tab',9);
    const manager=()=>key('m','KeyM',77,10),tools=()=>chooseTool('savedFilters');
    const fromManager=async()=>{await manager();await click(200,590);};
    const selectFolder=async()=>{await manager();await click(650,350);await click(200,166);};
    const clear=async()=>{await manager();await click(200,470);await esc();};
    async function current(){return JSON.parse(await durable(meta)).savedFilters;}
    async function expectStored(value){
        await until(async()=>{const stored=await current();assert.deepEqual(stored?.['未来格式'],unknown);
            assert.deepEqual(stored?.[preset],value);return true;},'named scope committed to IndexedDB');
    }
    await reload();await writer();await selectFolder();await manager();await click(200,410);await submit(tag);
    await click(650,410);await click(750,530);await esc();
    await fromManager();await click(327,606);await submit(preset);await expectStored(combination);
    await click(327,606);await submit(preset);await promptReady();await expectStored(combination);
    await esc();await esc();await esc();await writer();
    await reload();await writer();await clear();await tools();await enter();await writer();
    await key('a','KeyA',65,2);await chooseTool('saveExcerpt');await submit(future);
    await until(async()=>{const row=JSON.parse(await durable(meta)).articles[future+'.json'];return row?.folder===folder&&row.tags===tag&&await durable(root+'/'+future+'.json');},
        'new excerpt has matching actual classification');
    const displayed=s=>evaluate(`(()=>{const bytes=new TextEncoder().encode(${JSON.stringify(s)}+'\\0');
        for(let i=HEAPU8.indexOf(bytes[0]);i>=0;i=HEAPU8.indexOf(bytes[0],i+1))if(bytes.every((b,j)=>HEAPU8[i+j]===b))return true;
        return false;})()`);
    await chooseTool('listStats');await until(()=>displayed('已检查 2 / 2 篇 · 已跳过 0 篇'),'saved preset statistics include the new matching excerpt');
    await screenshot('browser-saved-filter-statistics.png');await esc();
    await chooseTool('collection');await tab();await tab();await key(' ','Space',32);
    await enter();await enter();await submit(book);const bytes=await until(()=>readFile(join(downloadDir,book+'.epub')),'saved filter anthology downloaded');
    await writeFile(join(build,'browser-saved-filter-scope.epub'),bytes);
    const archive=unzip(bytes),opf=[...archive.keys()].find(n=>n.endsWith('.opf'));
    const spine=await evaluate(`(()=>{const d=new DOMParser().parseFromString(${JSON.stringify(archive.get(opf).toString())},'application/xml');
        return [...d.querySelectorAll('itemref')].map(r=>d.getElementById(r.getAttribute('idref')).getAttribute('href'));})()`);
    const titles=[];for(const href of spine){const chapter=archive.get(posix.join(posix.dirname(opf),href));
        titles.push(await evaluate(`new DOMParser().parseFromString(${JSON.stringify(chapter.toString())},'application/xml').querySelector('title').textContent`));}
    assert.deepEqual(titles,[title,future]);await expectStored(combination);

    // Apply the same persisted selection on a narrow screen with actual touch.
    await clear();await metrics(320,640,true);await cdp('Emulation.setTouchEmulationEnabled',{enabled:true,maxTouchPoints:2});
    await manager();
    await cdp('Input.dispatchTouchEvent',{type:'touchStart',touchPoints:[{x:120,y:510,id:1}]});
    for(const y of [482,450,423]){
        await cdp('Input.dispatchTouchEvent',{type:'touchMove',touchPoints:[{x:120,y,id:1}]});await rendered();
    }
    await cdp('Input.dispatchTouchEvent',{type:'touchEnd',touchPoints:[]});await rendered();
    await tap(89,540);await screenshot('browser-saved-filter-phone.png');await tap(231,496);
    assert.equal(await evaluate('document.title'),title+'.json — Note Lab');
    await cdp('Emulation.setTouchEmulationEnabled',{enabled:false});await metrics(1100,760,false);
    await key('l','KeyL',76,10);await key('End','End',35);await enter();
    await until(()=>evaluate(`document.title===${JSON.stringify(future+'.json — Note Lab')}`),'phone preset exposes the new matching excerpt as the last article');
    await key('l','KeyL',76,10);await key('Home','Home',36);await enter();await writer();

    await clear();await selectFolder();await tools();await click(623,606);await enter();await expectStored(combination);
    await click(623,606);await tab();await enter();
    const folderOnly={version:1,folder,tag:'',status:0,material:0};await expectStored(folderOnly);
    await click(773,606);await enter();await expectStored(folderOnly);
    await click(773,606);await tab();await enter();await expectStored(undefined);
    await reload();await expectStored(undefined);
    proof.savedFilter={name:preset,titles,unknownVersionPreserved:true};
    pass('Saved filters restore their intersecting criteria, classify a newly created draft, agree with statistics and EPUB, and support touch, update and delete confirmation');
}
