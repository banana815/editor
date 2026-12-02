import assert from 'node:assert/strict';
import {mkdir,readFile} from 'node:fs/promises';
import {join} from 'node:path';

// The durable fixture "Beta needle 中文" has 12 visible characters and four
// words. Its pinned row is the first entry in the 1100-point desktop sidebar.
export async function checkArticleProperties({cdp,evaluate,rendered,key,click,chooseTool,submit,promptReady,
    openManager,propertiesMatch,until,profile,raw,beta,pass,proof}) {
    const original=await raw(beta);
    async function progressWidth() {
        await rendered();
        const {data}=await cdp('Page.captureScreenshot',{clip:{x:0,y:706,width:1100,height:54,scale:1}});
        return evaluate(`(async()=>{
            const image=await createImageBitmap(await(await fetch('data:image/png;base64,'+${JSON.stringify(data)})).blob());
            const ctx=new OffscreenCanvas(image.width,image.height).getContext('2d');
            ctx.drawImage(image,0,0);image.close();
            const {data:pixels,width,height}=ctx.getImageData(0,0,ctx.canvas.width,ctx.canvas.height);
            for(let y=0;y<height;y++){
                let x=0;
                while(x<width){
                    const i=4*(y*width+x);
                    if(pixels[i]!==72||pixels[i+1]!==146||pixels[i+2]!==116)break;
                    x++;
                }
                if(x)return x;
            }
            return 0;
        })()`);
    }
    await click(200,230);await submit('20');await propertiesMatch({goal:20});
    await key('Escape','Escape',27);
    const characters=await progressWidth();
    assert.ok(Math.abs(characters-660)<=1,`character goal should fill 12/20 of the bar, got ${characters}px`);
    await openManager();await click(200,230);await promptReady();
    await key('ArrowDown','ArrowDown',40);await key('Escape','Escape',27);
    await key('Escape','Escape',27);
    assert.equal(await progressWidth(),characters,'canceling a unit change preserves the character goal');
    await openManager();await click(200,230);await promptReady();
    const y=await evaluate('(Module.editorInputArea.y+Module.editorInputArea.h/2)*canvas.clientHeight/canvas.height');
    await click(754,y);await key('Enter','Enter',13);await propertiesMatch({goal:20,goalUnit:'words'});
    await key('Escape','Escape',27);
    const words=await progressWidth();
    assert.ok(Math.abs(words-220)<=1,`word goal should fill 4/20 of the bar, got ${words}px`);
    proof.goalProgressPixels={characters,words,width:1100};
    pass('The whole-article progress bar counts characters or words in mixed Chinese and English, and cancel preserves the prior metric');

    const synopsis='私有提要 Private editorial reminder';
    const excerpt=async()=>{
        await rendered();
        return (await cdp('Page.captureScreenshot',{clip:{x:18,y:123,width:200,height:22,scale:1}})).data;
    };
    const fallback=await excerpt();
    await chooseTool('synopsis');await submit(synopsis);await propertiesMatch({synopsis});
    const custom=await excerpt();assert.notEqual(custom,fallback,'the pinned library row shows the new synopsis');
    await chooseTool('synopsis');await promptReady();await key('a','KeyA',65,2);
    await cdp('Input.insertText',{text:'Discarded change'});await key('Escape','Escape',27);
    await propertiesMatch({synopsis});assert.equal(await excerpt(),custom,'cancel retains the original synopsis');
    await chooseTool('synopsis');await promptReady();await key('a','KeyA',65,2);
    await key('Backspace','Backspace',8);await key('Enter','Enter',13);
    await propertiesMatch({synopsis:undefined});assert.equal(await excerpt(),fallback,'clearing the synopsis restores the manuscript excerpt');
    await chooseTool('synopsis');await submit(synopsis);await propertiesMatch({synopsis});
    assert.equal(await raw(beta),original,'private metadata edits leave the manuscript bytes untouched');

    const downloads=join(profile,'private-article-exports');await mkdir(downloads);
    await cdp('Browser.setDownloadBehavior',{behavior:'allow',downloadPath:downloads});
    for(const [command,extension] of [['html','html'],['markdown','md'],['json','json']]){
        await chooseTool(command);
        const document=await until(()=>readFile(join(downloads,'001 Beta.'+extension),'utf8'),command+' download');
        assert.ok(document.includes('needle'),'export contains the article');
        assert.ok(!document.includes(synopsis)&&!document.includes('Private editorial reminder'),'export omits the private synopsis');
    }
    pass('Synopsis edits, cancellation and removal update the library excerpt, and private text stays out of HTML, Markdown and JSON downloads');
    await openManager();
}
