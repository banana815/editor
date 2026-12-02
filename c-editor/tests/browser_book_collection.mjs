// Build a second isolated workspace with one shared image and a broken draft.
import assert from 'node:assert/strict';
import {readFile,readdir,writeFile} from 'node:fs/promises';
import {join,posix} from 'node:path';
import {createHash} from 'node:crypto';
import {checkMaterialDraft} from './browser_material_draft.mjs';

export async function checkBookCollection({cdp,evaluate,reload,click,key,chooseTool,
    submit,promptReady,until,downloadDir,build,unzip,image,screenshot,durable,pass,proof}) {
    const names=['01 北岸','02 航线','03 暂存','04 附言','05 故障稿'];
    const folder='海岸专题',title='沿海札记 & 航线',privateNote='给编辑的私有计划';
    const relative='.notelab-restored/compilation-proof',root='/notes/'+relative;
    const filename=createHash('sha256').update(image).digest('hex')+'.png';
    const text=(type,value,attrs)=>({type,attrs,content:[{type:'text',text:value}]});
    const picture={type:'image',attrs:{src:'notelab-asset:'+filename,alt:'共用的海图'}};
    const entries=names.map((name,i)=>{
        const content=[text('paragraph',i===2?'Omit this entire field report.':'编辑现场 '+name)];
        if(i<2)content.push(text('heading','观测记录',{level:1}),picture);
        return [name+'.json',i===4?'bad\0file':JSON.stringify({type:'doc',content})];
    });
    const catalog={version:1,folders:[folder],articles:Object.fromEntries(names.map((name,i)=>[
        name+'.json',{folder:i<3?folder:'',synopsis:privateNote,tags:i===2?'extra-notes':'private-outline-tag',status:i===2?1:0}
    ]))};
    await evaluate(`new Promise((r,j)=>{
        FS.mkdirTree(${JSON.stringify(root+'/.notelab-writing/assets')});
        FS.writeFile(${JSON.stringify(root+'/.notelab-writing/assets/'+filename)},new Uint8Array(${JSON.stringify(Array.from(image))}));
        for(const [name,data] of ${JSON.stringify(entries)})FS.writeFile(${JSON.stringify(root+'/')}+name,data);
        FS.writeFile(${JSON.stringify(root+'/.notelab-writing/catalog.json')},${JSON.stringify(JSON.stringify(catalog))});
        FS.writeFile('/notes/.notelab-recovery/active.txt',${JSON.stringify(relative)});FS.syncfs(false,e=>e?j(e):r());
    })`);
    await reload();await until(()=>evaluate(`document.title===${JSON.stringify(names[0]+'.json — Note Lab')}`),'opened anthology fixture');
    await checkMaterialDraft({cdp,evaluate,reload,click,key,chooseTool,submit,until,durable,
        root,names,privateNote,downloadDir,build,unzip,screenshot,proof,pass});
    await key('m','KeyM',77,10);await click(650,350);await click(200,166); // First named folder
    await key('Home','Home',36,2);await key('ArrowRight','ArrowRight',39,8);await key('ArrowRight','ArrowRight',39,8);
    async function selection() {
        return evaluate(`(()=>{const data=new DataTransfer();
            document.activeElement.dispatchEvent(new ClipboardEvent('copy',{clipboardData:data,bubbles:true,cancelable:true}));
            return data.getData('text/plain');})()`);
    }
    assert.equal(await selection(),'编辑');
    const escape=()=>key('Escape','Escape',27),enter=()=>key('Enter','Enter',13);
    const space=()=>key(' ','Space',32),tab=()=>key('Tab','Tab',9);
    const up=()=>key('ArrowUp','ArrowUp',38),end=()=>key('End','End',35);
    await chooseTool('collection');await space();await enter();await escape();await escape();
    assert.equal(await selection(),'编辑','cancel restores the exact manuscript selection');

    await chooseTool('collection');await space(); // Explicitly add the marked source manuscript.
    await tab();await tab();await space();await enter(); // Append the two ordinary drafts in the folder.
    await end();await key('Delete','Delete',46);await key('ArrowUp','ArrowUp',38,1); // Remove 03, move 02 above 01
    await escape();await tab();await space(); // Show all drafts without changing the order
    await end();await up();await space(); // Add 04 from outside the current folder
    await end();await space();await enter();await enter();await submit(title); // Include broken 05
    // App diagnostics live in SDL's canvas prompt. Match the complete message
    // (neither the filename nor the parser message alone proves attribution).
    const diagnostic=names[4]+'.json：文章包含二进制内容';
    await until(()=>evaluate(`(()=>{const bytes=new TextEncoder().encode(${JSON.stringify(diagnostic)});
        for(let p=HEAPU8.indexOf(bytes[0]);p>=0;p=HEAPU8.indexOf(bytes[0],p+1))
            if(bytes.every((value,i)=>HEAPU8[p+i]===value))return true;
        return false;
    })()`),'failed publication names the invalid chapter');
    await promptReady();await screenshot('browser-longform-collection-error.png');
    assert.ok(!(await readdir(downloadDir)).includes(title+'.epub'),'a failed chapter produces no partial book');
    await escape();await end();await key('Delete','Delete',46);
    await screenshot('browser-longform-collection-order.png');
    await enter();await promptReady();
    // Exercise a platform save failure after the valid chapters have all been
    // assembled. Only this test profile's next EPUB download is interrupted.
    await evaluate(`(()=>{const create=URL.createObjectURL;URL.createObjectURL=function(blob){
        if(blob.type!=='application/epub+zip')return create.call(this,blob);
        URL.createObjectURL=create;window.bookDownloadFailed=true;throw Error('fixture download unavailable');
    };return true;})()`);
    await enter();await until(()=>evaluate('window.bookDownloadFailed===true'),'failed EPUB download request');
    await promptReady();assert.ok(!(await readdir(downloadDir)).includes(title+'.epub'));
    await enter(); // Retry with the same title and chapter order.
    const bytes=await until(()=>readFile(join(downloadDir,title+'.epub')),'corrected book downloads');
    await writeFile(join(build,'browser-longform-collection.epub'),bytes);
    const entriesByPath=unzip(bytes),xml=new TextDecoder('utf-8',{fatal:true});
    for(const data of entriesByPath.values())for(const secret of [privateNote,'private-outline-tag','Omit this entire field report.','"material"','素材稿'])
        assert.ok(!data.includes(Buffer.from(secret)),'unselected text and private metadata stay out of the anthology');
    const parse=(path,read)=>evaluate(`(()=>{const doc=new DOMParser().parseFromString(${JSON.stringify(xml.decode(entriesByPath.get(path)))},'application/xml');
        if(doc.querySelector('parsererror'))throw Error(doc.documentElement.textContent);
        return ${read};})()`);
    const opf=await parse('META-INF/container.xml',`doc.querySelector('rootfile').getAttribute('full-path')`);
    const pkg=await parse(opf,`({
        title:doc.getElementsByTagNameNS('http://purl.org/dc/elements/1.1/','title')[0].textContent,
        chapters:[...doc.querySelectorAll('itemref')].map(s=>doc.getElementById(s.getAttribute('idref')).getAttribute('href')),
        nav:doc.querySelector('item[properties~="nav"]').getAttribute('href'),
        images:[...doc.querySelectorAll('item[media-type="image/png"]')].map(i=>i.getAttribute('href'))
    })`);
    assert.equal(pkg.title,title);assert.equal(pkg.chapters.length,3);assert.equal(pkg.images.length,1);
    const resolve=(from,url)=>posix.join(posix.dirname(from),decodeURIComponent(url));
    const paths=pkg.chapters.map(href=>resolve(opf,href)),nav=resolve(opf,pkg.nav),assetPath=resolve(opf,pkg.images[0]);
    assert.deepEqual(entriesByPath.get(assetPath),image);
    assert.equal([...entriesByPath.keys()].filter(name=>name.endsWith('.png')).length,1);
    const actual=[];
    for(const path of paths)actual.push(await parse(path,`({title:doc.querySelector('title').textContent,
        text:doc.querySelector('body').textContent,heading:doc.querySelector('body h1')?.id,
        img:doc.querySelector('img')?.getAttribute('src')})`));
    assert.deepEqual(actual.map(c=>c.title),[names[1],names[0],names[3]]);
    for(let i=0;i<actual.length;i++){
        assert.ok(actual[i].text.includes('编辑现场 '+actual[i].title));
        if(i<2)assert.equal(resolve(paths[i],actual[i].img),assetPath);
    }
    const toc=await parse(nav,`[...doc.querySelector('nav').querySelectorAll('a')].map(a=>[a.textContent,a.getAttribute('href')])`);
    const expectedToc=actual.flatMap((c,i)=>[[c.title,paths[i]],...(i<2?[['观测记录',paths[i]+'#'+c.heading]]:[])]);
    assert.deepEqual(toc.map(([label,url])=>[label,resolve(nav,url)]),expectedToc,'each title and repeated heading resolves in its own chapter');
    assert.equal(await selection(),'编辑','successful book export also restores the selection');
    assert.equal(await evaluate(`FS.readFile(${JSON.stringify(root+'/'+entries[0][0])},{encoding:'utf8'})`),entries[0][1]);
    proof.collection={chapters:actual.map(c=>c.title),tocEntries:toc.length,imageResources:pkg.images.length,bytes:bytes.length};
    pass('Selecting and reordering drafts, removing a broken chapter and retrying a failed download preserve the EPUB spine, heading links and shared image');
}
