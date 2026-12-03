// Read the actual downloaded OPC package with Chromium's namespace-aware XML parser.
import assert from 'node:assert/strict';
import {readFile,readdir,unlink,writeFile} from 'node:fs/promises';
import {join,posix} from 'node:path';

async function wordDownload({chooseTool,until,downloadDir,build,unzip,evaluate},proofName) {
    const before=new Set(await readdir(downloadDir));
    await chooseTool('word');
    const name=await until(async()=>(await readdir(downloadDir)).find(n=>n.endsWith('.docx')&&!before.has(n)),'Word file downloaded');
    const bytes=await readFile(join(downloadDir,name));
    await writeFile(join(build,proofName),bytes);
    // Chromium can replace the same suggested name when exporting another style.
    await unlink(join(downloadDir,name));
    const entries=unzip(bytes),xml=new TextDecoder('utf-8',{fatal:true}),parts={};
    for(const [path,data] of entries)if(/(?:\.xml|\.rels)$/.test(path))parts[path]=xml.decode(data);
    const data=await evaluate(`(()=>{
        const docs={};for(const [path,text] of Object.entries(${JSON.stringify(parts)})){
            const doc=new DOMParser().parseFromString(text,'application/xml');
            if(doc.querySelector('parsererror'))throw Error(path+': '+doc.documentElement.textContent);
            docs[path]=doc;
        }
        const word='http://schemas.openxmlformats.org/wordprocessingml/2006/main';
        const rel='http://schemas.openxmlformats.org/officeDocument/2006/relationships';
        const find=(node,ns,local)=>Array.from(node.getElementsByTagNameNS(ns,local));
        const attr=(node,key)=>node?.getAttributeNS(word,key);
        const d=docs['word/document.xml'];
        const relations=path=>find(docs[path],'*','Relationship').map(r=>({
            id:r.getAttribute('Id'),type:r.getAttribute('Type'),target:r.getAttribute('Target'),mode:r.getAttribute('TargetMode')}));
        const paragraphs=find(d,word,'p').map(p=>({
            text:find(p,word,'t').map(n=>n.textContent).join(''),
            style:attr(find(p,word,'pStyle')[0],'val'),numId:attr(find(p,word,'numId')[0],'val'),
            breaks:find(p,word,'br').length,
            italic:find(p,word,'r').filter(r=>find(r,word,'i').length).map(r=>find(r,word,'t').map(n=>n.textContent).join(''))
        }));
        return {namespace:d.documentElement.namespaceURI,rootRels:relations('_rels/.rels'),
            documentRels:relations('word/_rels/document.xml.rels'),paragraphs,
            types:find(docs['[Content_Types].xml'],'*','Override').map(n=>[n.getAttribute('PartName'),n.getAttribute('ContentType')]),
            images:find(d,'http://schemas.openxmlformats.org/drawingml/2006/main','blip').map(n=>n.getAttributeNS(rel,'embed')),
            descriptions:find(d,'*','docPr').map(n=>n.getAttribute('descr')),
            links:find(d,word,'hyperlink').map(n=>n.getAttributeNS(rel,'id')),
            styles:find(docs['word/styles.xml'],word,'style').map(n=>attr(n,'styleId'))};
    })()`);
    assert.equal(data.namespace,'http://schemas.openxmlformats.org/wordprocessingml/2006/main');
    const docTarget=data.rootRels.find(r=>r.type.endsWith('/officeDocument'))?.target;
    assert.equal(posix.normalize('/'+docTarget),'/word/document.xml');
    assert.ok(data.types.some(([name,type])=>name==='/word/document.xml'&&type==='application/vnd.openxmlformats-officedocument.wordprocessingml.document.main+xml'));
    for(const relation of data.documentRels.filter(r=>r.mode!=='External')){
        const path=posix.resolve('/word',relation.target).slice(1);assert.ok(entries.has(path),'Word relationship targets '+path);
    }
    return {name,entries,...data,bytes:bytes.length};
}

export async function checkRichWord(options) {
    const {image,synopsis,pass,proof,asset,evaluate,chooseTool,until,downloadDir,screenshot}=options;
    const out=await wordDownload(options,'browser-word-validation.docx');
    for(const [name,data] of out.entries)for(const secret of [synopsis,'longform,images']){
        assert.ok(!data.includes(Buffer.from(secret)),'private writing metadata omitted from '+name);
    }
    const headings=out.paragraphs.filter(p=>/^Heading[1-6]$/.test(p.style)).map(p=>[p.style,p.text]);
    assert.deepEqual(headings,[['Heading1','海岸 <日志>'],['Heading2','旧港 & 航线']]);
    assert.ok(headings.every(([style])=>out.styles.includes(style)));
    assert.ok(out.paragraphs.some(p=>p.numId&&p.text.includes('First item')),'an editable list represents the typed items');
    const text=out.paragraphs.map(p=>p.text).join('\n');
    for(const content of ['Restored edit ','console.log("<hello>");','A local image'])assert.ok(text.includes(content),content);
    assert.equal(out.images.length,3);assert.ok(out.descriptions.includes('Illustration <alt>'));
    const paths=new Set(out.images.map(id=>{
        const r=out.documentRels.find(r=>r.id===id);assert.ok(r.type.endsWith('/image'));return posix.resolve('/word',r.target).slice(1);
    }));
    assert.equal(paths.size,1);assert.deepEqual(out.entries.get([...paths][0]),image);
    assert.ok(out.links.some(id=>out.documentRels.some(r=>r.id===id&&r.mode==='External'&&r.target==='https://example.invalid/blog-reference')));
    const before=new Set(await readdir(downloadDir));
    await evaluate(`FS.rename(${JSON.stringify(asset)},${JSON.stringify(asset+'.held')});true`);
    try {
        await chooseTool('word');
        await screenshot('browser-word-missing-image.png');
        // A subsequent successful download proves the failed Word action returned.
        await chooseTool('json');
        await until(async()=>(await readdir(downloadDir)).some(n=>n.endsWith('.json')&&!before.has(n)),'JSON download after missing Word image');
        assert.ok(!(await readdir(downloadDir)).some(n=>n.endsWith('.docx')&&!before.has(n)),'missing image produces no partial Word file');
    } finally {
        await evaluate(`FS.rename(${JSON.stringify(asset+'.held')},${JSON.stringify(asset)});true`);
    }
    proof.word={bytes:out.bytes,headings,images:out.images.length,resources:paths.size,paragraphs:out.paragraphs.length};
    pass('Downloaded Word document contains editable headings, lists, code, a live external hyperlink and three illustrations backed by one original PNG');
}

export async function checkCitedWord(options,profile,citation,quotation,item) {
    const out=await wordDownload(options,'browser-word-'+profile+'.docx');
    const text=out.paragraphs.map(p=>p.text).join('\n');
    for(const part of [citation,item.title,...quotation.split('\n')])assert.ok(text.includes(part),profile+' Word contains '+part);
    const quote=out.paragraphs.find(p=>p.style==='Quote');
    assert.equal(quote?.text,quotation.replaceAll('\n',''));assert.equal(quote.breaks,quotation.split('\n').length-1);
    const bibliography=out.paragraphs.filter(p=>p.style==='Bibliography');
    assert.ok(bibliography.some(p=>p.text.includes(item.title)));
    assert.ok(bibliography.flatMap(p=>p.italic).join('').includes(item['container-title']),'journal title retains CSL italics');
    assert.ok(!text.includes('cslRenderJson')&&!text.includes('sourceDigest'));
    console.log('PASS: downloaded '+profile.toUpperCase()+' Word has the regenerated citation, quote and Unicode bibliography');
}
