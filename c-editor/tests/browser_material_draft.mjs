import assert from 'node:assert/strict';
import {readFile,writeFile} from 'node:fs/promises';
import {join} from 'node:path';

export async function checkMaterialDraft({cdp,evaluate,reload,click,key,chooseTool,submit,until,durable,
    root,names,privateNote,downloadDir,build,unzip,screenshot,proof,pass}) {
    const [source,body,extra]=names,filename=source+'.json',path=root+'/'+filename;
    const meta=root+'/.notelab-writing/catalog.json';
    const manager=()=>key('m','KeyM',77,10),esc=()=>key('Escape','Escape',27);
    const enter=()=>key('Enter','Enter',13),tab=()=>key('Tab','Tab',9);
    const folder=async()=>{await manager();await click(650,350);await click(200,166);};
    async function marked(value) {
        await until(async()=>{
            const row=JSON.parse(await durable(meta))?.articles[filename];
            return row?.material===value && row?.synopsis===privateNote;
        },'material flag and synopsis committed to IndexedDB');
    }
    async function rowDetail(){
        return (await cdp('Page.captureScreenshot',{clip:{x:18,y:144,width:144,height:22,scale:1}})).data;
    }
    async function chooseFirst(name){
        await key('l','KeyL',76,10);await key('Home','Home',36);await enter();
        await until(()=>evaluate(`document.title===${JSON.stringify(name+'.json — Note Lab')}&&document.activeElement.id==='editor-input'`),
            'first visible filtered draft is '+name);
    }
    const original=await durable(path),without=await rowDetail();
    await chooseTool('material');await marked(true);
    const badge=await rowDetail();assert.notEqual(badge,without,'the article row paints its material designation');
    await chooseTool('material');await marked(false);assert.equal(await rowDetail(),without);
    await chooseTool('material');await marked(true);await reload();
    assert.equal(await rowDetail(),badge,'the material label is still visible after opening the workspace again');
    assert.equal(await durable(path),original,'changing the private designation preserves exact manuscript bytes');
    await screenshot('browser-longform-material-library.png');

    // Intersect the folder, tag and draft status with the manuscript type.
    await folder();await manager();await click(200,410);await submit('private-outline-tag');
    await click(650,410);await click(750,530);await esc();
    assert.equal(await evaluate('document.title'),filename+' — Note Lab');
    await key('Home','Home',36,2);
    const edit='补记：潮位略升。';
    await cdp('Input.insertText',{text:edit});
    await until(async()=>(await durable(path)).includes(edit),'hidden active manuscript can still be edited and saved');
    await key('z','KeyZ',90,2);await until(async()=>await durable(path)===original,'undo restores the exact source');
    await chooseFirst(body);
    await manager();await key('m','KeyM',77);await esc();await chooseFirst(source);
    await manager();await click(200,470);await esc(); // Clear all filters.
    await folder();
    const book='沿海专题初稿';
    await chooseTool('collection');await tab();await tab();await key(' ','Space',32);
    await enter();await enter();await submit(book);
    const bytes=await until(()=>readFile(join(downloadDir,book+'.epub')),'bulk-selected EPUB download');
    await writeFile(join(build,'browser-longform-material-bulk.epub'),bytes);
    const zip=unzip(bytes);
    const titles=await evaluate(`(()=>{
        const documents=${JSON.stringify(Object.fromEntries([...zip].filter(([name])=>name.endsWith('.opf')||name.endsWith('.xhtml')).map(([name,bytes])=>[name,bytes.toString('utf8')])))};
        const parse=name=>{const doc=new DOMParser().parseFromString(documents[name],'application/xml');
            if(doc.querySelector('parsererror'))throw Error('invalid '+name);return doc;};
        const opf=parse(Object.keys(documents).find(name=>name.endsWith('.opf')));
        return [...opf.querySelectorAll('itemref')].map(ref=>{
            const href=opf.getElementById(ref.getAttribute('idref')).getAttribute('href');
            return parse(href).querySelector('title').textContent;
        });})()`);
    assert.deepEqual(titles,[body,extra],'bulk selection exports just the ordinary drafts in folder order');
    for(const bytes of zip.values())for(const secret of [source,'编辑现场 '+source,privateNote,'"material"'])
        assert.ok(!bytes.includes(Buffer.from(secret)),'bulk publication omits material and private metadata');
    proof.bulkManuscripts=titles;
    pass('A material flag survives IndexedDB reload, combined filters preserve the editable source, and bulk EPUB selection includes only ordinary manuscripts');
    await manager();await click(200,470);await esc(); // The next book starts from the complete collection.
}
