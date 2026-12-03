import assert from 'node:assert/strict';
import {createServer} from 'node:http';
import {createReadStream} from 'node:fs';
import {stat} from 'node:fs/promises';
import {join} from 'node:path';

const types={'notelab.html':'text/html; charset=utf-8','notelab.js':'application/javascript',
    'notelab.wasm':'application/wasm','notelab.data':'application/octet-stream'};
export function manuscriptServer(build) {
    return createServer(async(req,res)=>{
        const name=req.url.slice(1);
        if(!Object.hasOwn(types,name)){res.writeHead(404).end();return;}
        try{
            const path=join(build,name),file=await stat(path);
            res.writeHead(200,{'Content-Type':types[name],'Content-Length':file.size});
            createReadStream(path).on('error',()=>res.destroy()).pipe(res);
        }catch{res.writeHead(500).end();}
    });
}

export async function verifyManuscript({keys,click,evaluate,until,ready,rendered,reload,capture}) {
    const primaryReturn='\uE006',keypadEnter='\uE007',control='\uE009',shift='\uE008',end='\uE010',left='\uE012';
    const filename='纸舟.md',path='/notes/'+filename,body='Tide 中文';
    await click(118,24);
    await until(()=>evaluate("document.activeElement.id==='editor-input'"),'new filename field');
    await keys('纸舟');await keys([keypadEnter]);
    await until(()=>evaluate('FS.analyzePath('+JSON.stringify(path)+').exists'),'article created with numeric keypad Enter');
    await click(400,200);await keys(body);
    await keys([keypadEnter]);await keys('海岸');await keys([primaryReturn]);await keys('尾声');
    async function durableText(){
        return evaluate(`new Promise((res,rej)=>{const req=indexedDB.open('/notes');req.onerror=()=>rej(req.error);
        req.onsuccess=()=>{const db=req.result;const get=db.transaction('FILE_DATA').objectStore('FILE_DATA').get(${JSON.stringify(path)});
        get.onsuccess=()=>{res(get.result?new TextDecoder().decode(get.result.contents):'');db.close()};
        get.onerror=()=>{rej(get.error);db.close()};};})`);
    }
    async function savedBlocks(expected) {
        const encoded=JSON.stringify(expected);
        return until(async()=>{
            const html=await durableText();
            if(!html)return false;
            const contents=await evaluate(`JSON.stringify(Array.from(new DOMParser().parseFromString(${JSON.stringify(html)},'text/html').body.children,
                p=>[p.tagName,p.textContent]))`);
            const clean=await evaluate('!Module.editorUnsaved && !Module.editorPersistencePending && !Module.editorInputPending');
            return contents===encoded && clean && html;
        },'durable manuscript structure '+encoded);
    }
    const paragraphs=values=>values.map(value=>['P',value]);
    const saved=await savedBlocks(paragraphs([body,'海岸','尾声']));
    const started=await evaluate('performance.timeOrigin');
    await reload();
    await until(async()=>await evaluate('performance.timeOrigin')!==started,'new document');await ready();
    await until(()=>evaluate('document.title.includes('+JSON.stringify(filename)+')'),'restored active article');
    assert.equal(await evaluate('FS.readFile('+JSON.stringify(path)+',{encoding:"utf8"})'),saved);
    await keys([end],[control]);await keys([left],[shift]);await keys('章');
    await savedBlocks(paragraphs([body,'海岸','尾章']));await rendered();
    const png=await capture();
    const ink=await evaluate(`(async()=>{
        const source=await fetch('data:image/png;base64,'+${JSON.stringify(png)});
        const bitmap=await createImageBitmap(await source.blob());
        const canvas=new OffscreenCanvas(bitmap.width,bitmap.height),ctx=canvas.getContext('2d');
        ctx.drawImage(bitmap,0,0);bitmap.close();
        const area=Module.editorInputArea,pixels=ctx.getImageData(Math.ceil(area.x),Math.ceil(area.y),160,160).data;
        let count=0;for(let i=0;i<pixels.length;i+=4)if(pixels[i]<130 && pixels[i+1]<130 && pixels[i+2]<130)count++;
        return count;
    })()`);
    assert.ok(ink>160,'The restored manuscript must contain rendered text');
    // Exercise browser-reserved outline and find shortcuts on the live canvas.
    await keys([primaryReturn]);await keys('# ');await keys('港口');await keys([primaryReturn]);
    await keys('## ');await keys('潮位观测');await keys([primaryReturn]);await keys('三寸');
    const blocks=[['P',body],['P','海岸'],['P','尾章'],['H1','港口'],['H2','潮位观测'],['P','三寸']];
    await savedBlocks(blocks);
    await keys('o',[control,shift]);await keys('f',[control]);await keys('潮 观');await keys([keypadEnter]);
    await keys('校');
    blocks[4][1]='校潮位观测';
    await savedBlocks(blocks);
    return png;
}
