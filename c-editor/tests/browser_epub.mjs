// Inspect the actual downloaded publication independently of the C packager.
import assert from 'node:assert/strict';
import {readFile,writeFile} from 'node:fs/promises';
import {join,posix} from 'node:path';

export async function epubChapterTitles(entries,evaluate) {
    const read=(path,query)=>evaluate(`(()=>{
        const doc=new DOMParser().parseFromString(${JSON.stringify(entries.get(path).toString('utf8'))},'application/xml');
        if(doc.querySelector('parsererror'))throw Error(doc.documentElement.textContent);
        return ${query};
    })()`);
    const opf=await read('META-INF/container.xml',"doc.querySelector('rootfile').getAttribute('full-path')");
    const chapters=await read(opf,`[...doc.querySelectorAll('spine itemref')].map(ref=>
        doc.getElementById(ref.getAttribute('idref')).getAttribute('href'))`);
    return Promise.all(chapters.map(href=>read(posix.join(posix.dirname(opf),decodeURIComponent(href)),
        "doc.querySelector('head title').textContent")));
}

export async function checkEpubDownload({chooseTool,until,downloadDir,build,unzip,evaluate,image,synopsis,pass,proof}) {
    await chooseTool('epub');
    const bytes=await until(()=>readFile(join(downloadDir,'001 Images.epub')),'EPUB file downloaded');
    // Keep the actual download available for EPUBCheck, including on failure.
    await writeFile(join(build,'browser-longform-validation.epub'),bytes);
    const entries=unzip(bytes);
    assert.equal([...entries.keys()][0],'mimetype');
    assert.equal(bytes.readUInt16LE(8),0,'OCF mimetype uses ZIP store');
    assert.equal(bytes.readUInt16LE(28),0,'OCF mimetype has no extra header');
    assert.equal(entries.get('mimetype').toString(),'application/epub+zip');
    for(const [name,data] of entries) {
        assert.ok(!data.includes(Buffer.from(synopsis))&&!data.includes(Buffer.from('longform,images')),
            'private planning metadata stays out of '+name);
    }
    const xml=new TextDecoder('utf-8',{fatal:true});
    function source(path) {
        assert.ok(entries.has(path),'EPUB contains '+path);
        return xml.decode(entries.get(path));
    }
    // Parse as XML, since HTML parsing would silently repair invalid output.
    const readXml=(path,inspect)=>evaluate(`(()=>{
        const doc=new DOMParser().parseFromString(${JSON.stringify(source(path))},'application/xml');
        if(doc.querySelector('parsererror'))throw Error(doc.documentElement.textContent);
        return ${inspect};
    })()`);
    const container=await readXml('META-INF/container.xml',`doc.querySelector('rootfile').getAttribute('full-path')`);
    const pkg=await readXml(container,`({
        version:doc.documentElement.getAttribute('version'),
        title:doc.getElementsByTagNameNS('http://purl.org/dc/elements/1.1/','title')[0].textContent,
        language:doc.getElementsByTagNameNS('http://purl.org/dc/elements/1.1/','language')[0].textContent,
        spine:[...doc.querySelectorAll('spine itemref')].map(el=>el.getAttribute('idref')),
        items:[...doc.querySelectorAll('manifest item')].map(el=>({id:el.id,href:el.getAttribute('href'),
            type:el.getAttribute('media-type'),nav:(el.getAttribute('properties')||'').split(/\\s+/).includes('nav')}))
    })`);
    assert.equal(pkg.version,'3.0');assert.equal(pkg.title,'001 Images');assert.ok(pkg.language);
    const resolve=(from,href)=>posix.join(posix.dirname(from),decodeURIComponent(href));
    for(const item of pkg.items) assert.ok(entries.has(resolve(container,item.href)),'manifest href exists: '+item.href);
    const navItem=pkg.items.find(item=>item.nav),bodyItem=pkg.items.find(item=>item.id===pkg.spine[0]);
    assert.ok(navItem&&bodyItem);assert.equal(pkg.spine.length,1);
    const bodyPath=resolve(container,bodyItem.href),navPath=resolve(container,navItem.href);
    const body=await readXml(bodyPath,`({
        namespace:doc.documentElement.namespaceURI,
        headings:[...doc.querySelectorAll('h1,h2,h3,h4,h5,h6')].map(h=>[h.textContent,h.id]),
        images:[...doc.querySelectorAll('img')].map(i=>[i.getAttribute('src'),i.getAttribute('alt')]),
        link:doc.querySelector('a').getAttribute('href'),code:doc.querySelector('pre code').textContent,
        caption:doc.querySelector('figcaption')?.textContent
    })`);
    assert.equal(body.namespace,'http://www.w3.org/1999/xhtml');
    assert.deepEqual(body.headings.map(([title])=>title),['海岸 <日志>','旧港 & 航线']);
    assert.equal(body.link,'https://example.invalid/blog-reference');assert.ok(body.code.includes('console.log("<hello>");'));
    assert.equal(body.images.length,3);assert.ok(body.images.some(([,alt])=>alt==='Illustration <alt>'));
    assert.equal(body.caption,'A local image');
    const imagePaths=new Set(body.images.map(([href])=>resolve(bodyPath,href)));
    assert.equal(imagePaths.size,1,'repeated illustrations reuse the same packaged image');
    const [imagePath]=imagePaths;assert.deepEqual(entries.get(imagePath),image);
    assert.ok(pkg.items.some(item=>item.type==='image/png'&&resolve(container,item.href)===imagePath));
    const toc=await readXml(navPath,`Array.from([...doc.querySelectorAll('nav')]
        .find(n=>n.getAttributeNS('http://www.idpf.org/2007/ops','type')==='toc').querySelectorAll('a'),
        a=>[a.textContent,a.getAttribute('href'),a.parentElement.parentElement.closest('li')?.querySelector('a')?.textContent||null])`);
    assert.deepEqual(toc.map(([title])=>title),body.headings.map(([title])=>title));
    assert.deepEqual(toc.map(([, ,parent])=>parent),[null,'海岸 <日志>'],'the subheading belongs to the first chapter in the TOC');
    for(const [i,[,href]] of toc.entries()) {
        const [file,fragment]=href.split('#');
        assert.equal(resolve(navPath,file),bodyPath);
        assert.ok(fragment);assert.equal(decodeURIComponent(fragment),body.headings[i][1]);
    }
    proof.epub={bytes:bytes.length,headings:toc.length,images:body.images.length,resources:imagePaths.size};
    pass('Downloaded EPUB resolves its package, spine, heading links and embedded images, preserves Unicode and omits private planning metadata');
}
