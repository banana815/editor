// Exercise the publishing workspace's article list in an isolated restored library.
import assert from 'node:assert/strict';
import {toolsTargets} from './browser_tools.mjs';

export async function checkArticleSidebar({cdp,evaluate,rendered,reload,activeArticle,persistedArticle,pickArticle,until,
    key,click,tap,raw,text,saved,durable,treeText,screenshot,pass,proof}){
    const sidebarRoot='/notes/.notelab-restored/field-journal';
    const sidebarDraft='Atlas of the inlet';
    const twinTitle='河口潮线观测：冬至后第一周的湿地步行调查';
    const fieldNotes=[
        {title:sidebarDraft,intro:'The inlet changes shape at low tide. 沿着湿地的木桥向东走。',folder:'手记'},
        {title:twinTitle+' · 东堤',intro:'蓝色浮标在晨雾里移动。The eastern embankment at dawn.',pinned:true,folder:'田野调查',status:1},
        {title:twinTitle+' · 西堤',intro:'Wind recordings from the west bank. 西堤的芦苇发出沙沙声。',pinned:true,folder:'田野调查',status:1},
        {title:'Field recordings',intro:'退潮前的潮声与村落的清晨广播交织在一起。',status:2,folder:'音景'},
        {title:'Harbour letters',intro:'A letter from the boatbuilder arrived before the ferry.',folder:'通信'},
        {title:'Low-water crossing',intro:'石桥在低潮时露出水面。'},
        {title:'Walking the breakwater',intro:'沿着防波堤，把每一段潮痕记在图上。',status:2,folder:'路线'},
        {title:'上游的避风港',intro:'渡口边的灯刚刚亮起。'},
    ];
    for(const bank of ['东岸','南岸','北岸','西岸']){
        for(const [i,place] of ['旧船坞','湿地站','灯塔','晒盐场','石桥','浅滩','红树林','芦苇荡','风向标','防波堤'].entries()){
            fieldNotes.push({title:bank+'观察 · '+place,intro:place+'的观测手记，来自'+bank+'巡访当天的录音与草图。',
                folder:i%3===0?'田野调查':'',status:i%4===2?1:0});
        }
    }
    const sidebarFiles=fieldNotes.map(n=>{
        const paragraph=text=>({type:'paragraph',content:[{type:'text',text}]});
        const content=[paragraph(n.intro)];
        if(n.title===sidebarDraft){
            const heading=(level,text)=>({type:'heading',attrs:{level},content:[{type:'text',text}]});
            content.unshift(heading(1,'河口岸线志'));
            content.push(paragraph('海风越过堤岸时，我们决定留下记录最后一艘渡船。'));
            for(const station of ['旧港清晨','沿堤步行','石桥下游','湿地站的午后','渔村口述','盐田的黄昏','返航记录']){
                content.push(heading(2,station),paragraph('船工用木尺量出水线，把潮痕画在图纸的边缘。那条路在低潮时通往灯塔，涨潮后便重新隐入水中。'),
                    paragraph('We followed the old seawall past the boatyard. Beyond the reeds, a second ferry was preparing to leave.'),
                    paragraph('南风带来了远处的潮声。沿岸亮起的灯火将彼此相隔的村落连在了一起。'));
            }
            content.push({type:'paragraph',content:[{type:'text',text:'涨潮时分 · Returning tide',marks:[{type:'textStyle',attrs:{color:'#ad2154'}}]}]},
                paragraph('原稿留字'));
        }
        return [n.title+'.json',JSON.stringify({type:'doc',attrs:{journal:'wetlands'},content})];
    });
    const sidebarCatalog={version:1,folders:['手记','田野调查','音景','通信','路线'],articles:Object.fromEntries(fieldNotes.map(n=>[
        n.title+'.json',{folder:n.folder||'',status:n.status||0,pinned:!!n.pinned}
    ]))};
    async function seedSidebar(){
        await evaluate(`new Promise((resolve,reject)=>{
            FS.mkdirTree(${JSON.stringify(sidebarRoot+'/.notelab-writing')});FS.mkdirTree('/notes/.notelab-recovery');
            for(const [name,value] of ${JSON.stringify(sidebarFiles)})FS.writeFile(${JSON.stringify(sidebarRoot+'/')}+name,value);
            FS.writeFile(${JSON.stringify(sidebarRoot+'/.notelab-writing/catalog.json')},${JSON.stringify(JSON.stringify(sidebarCatalog))});
            FS.writeFile('/notes/.notelab-recovery/active.txt','.notelab-restored/field-journal');
            FS.syncfs(false,e=>e?reject(e):resolve());
        })`);
        await reload();await activeArticle(sidebarDraft);
    }
    async function sidebarInk(w,dpr,rowHeight){
        await rendered();const {data}=await cdp('Page.captureScreenshot');
        return evaluate(`(async()=>{
            const image=await createImageBitmap(await(await fetch('data:image/png;base64,'+${JSON.stringify(data)})).blob());
            const ctx=new OffscreenCanvas(image.width,image.height).getContext('2d');
            ctx.drawImage(image,0,0);image.close();
            const {data:rgba,width}=ctx.getImageData(0,0,ctx.canvas.width,ctx.canvas.height);
            const top=${w<700?142:96},d=${dpr},step=${rowHeight};
            const ink=(x,y)=>{const i=(y*width+x)*4;return rgba[i]<140&&rgba[i+1]<140&&rgba[i+2]<140;};
            const band=(start,end)=>{
                let different=0,first=0,second=0;
                for(let y=(top+start)*d;y<(top+end)*d;y++)for(let x=18*d;x<222*d;x++){
                    const a=ink(x,y),b=ink(x,y+step*d);if(a)first++;if(b)second++;if(a!==b)different++;
                }
                return {first,second,different};
            };
            const rails={candidate:[],current:[]};
            const bottom=ctx.canvas.height/d-(d===2?50:32);
            for(let y=top;y<bottom;y++)for(const [kind,x,r,g,b] of [
                ['candidate',5,119,150,129],['current',7,66,113,87]
            ]){
                const i=(y*d*width+x*d)*4;
                if(rgba[i]===r&&rgba[i+1]===g&&rgba[i+2]===b)rails[kind].push(y);
            }
            const center=ys=>ys.length?(ys[0]+ys.at(-1))/2:null;
            let markerFirst=null,markerLast=null;
            for(let y=top*d;y<bottom*d;y++)for(let x=250*d;x<width;x++){
                const i=(y*width+x)*4;
                if(rgba[i]>130&&rgba[i+1]<68&&rgba[i+2]<130&&rgba[i]-rgba[i+1]>100){
                    if(markerFirst===null)markerFirst=y;markerLast=y;break;
                }
            }
            return {title:band(3,26),excerpt:band(27,48),row:band(3,step-4),candidate:center(rails.candidate),current:center(rails.current),
                manuscriptY:markerFirst===null?null:(markerFirst+markerLast)/(2*d)};
        })()`);
    }
    await cdp('Emulation.setDeviceMetricsOverride',{width:1100,height:760,deviceScaleFactor:1,mobile:false});
    await cdp('Emulation.setTouchEmulationEnabled',{enabled:false});await seedSidebar();
    const ordered=fieldNotes.toSorted((a,b)=>Number(!!b.pinned)-Number(!!a.pinned)||
        Buffer.compare(Buffer.from(a.title+'.json'),Buffer.from(b.title+'.json'))).map(n=>n.title);
    const draftPath=sidebarRoot+'/'+sidebarDraft+'.json';
    const before=await raw(draftPath),siblingPath=sidebarRoot+'/'+ordered[1]+'.json',siblingBytes=await raw(siblingPath);
    const title=()=>evaluate('document.title');
    const reader=()=>evaluate('document.activeElement===canvas');
    const openList=()=>key('l','KeyL',76,10);
    const state=(width=1100)=>sidebarInk(width,width===390?2:1,72);
    const twinInk=await until(async()=>{const s=await state();return s.excerpt.different>140&&s;},'distinct excerpt text appears for the two near-identical names');
    assert.ok(twinInk.title.different>20,'both visible titles retain their distinguishing endings');
    await screenshot('browser-writing-article-library-desktop.png');
    await key('End','End',35,2);
    for(let i=0;i<4;i++)await key('ArrowLeft','ArrowLeft',37,8);
    const beforeLandmark=(await state()).manuscriptY;
    assert.notEqual(beforeLandmark,null,'the near-end reading landmark is visible after selecting the final four characters');
    await openList();assert.ok(await reader(),'Ctrl+Shift+L transfers keyboard ownership to the article list');
    const taken=await state();assert.ok(taken.current!==null && Math.abs(taken.current-taken.candidate)<2,'keyboard starts on the active article');
    await key('ArrowUp','ArrowUp',38);const previous=await state();
    assert.ok(previous.candidate<taken.candidate-60 && previous.current===taken.current,'arrow moves the candidate independently of the current draft');
    await key('Home','Home',36);const home=await state();await key('PageDown','PageDown',34);
    const paged=await state();assert.ok(paged.candidate-home.candidate>360,'Page Down advances a visible page through the article list');
    await key('PageUp','PageUp',33);assert.equal((await state()).candidate,home.candidate);
    await key('End','End',35);await key('ArrowUp','ArrowUp',38);
    await screenshot('browser-writing-article-library-keyboard.png');
    assert.equal(await title(),sidebarDraft+'.json — Note Lab');assert.equal(await raw(draftPath),before);
    await key('Escape','Escape',27);await activeArticle(sidebarDraft);
    const restoredLandmark=(await state()).manuscriptY;
    assert.ok(restoredLandmark!==null && Math.abs(restoredLandmark-beforeLandmark)<2,'Esc restores the manuscript reading line');
    await cdp('Input.insertText',{text:'保留选区'});await saved(draftPath,treeText(JSON.parse(before)).replace('原稿留字','保留选区'));
    await key('z','KeyZ',90,2);await saved(draftPath,treeText(JSON.parse(before)));
    pass('Keyboard article browsing distinguishes the active draft and candidate, pages through 48 manuscripts, and Escape restores the reading line and text selection');
    await openList();await key('Home','Home',36);await key('ArrowDown','ArrowDown',40);await key('Enter','Enter',13);
    await activeArticle(ordered[1]);assert.equal(await raw(siblingPath),siblingBytes);
    assert.ok((await text(siblingPath)).includes('west bank'),'Enter opens the exact western field note');
    await openList();await key('End','End',35);await key('Enter','Enter',13);
    await activeArticle(ordered.at(-1));
    const {open,tab,item}=toolsTargets(1100,760);
    await click(...open);await click(...tab('article'));await click(...item(6));
    await openList();
    const deep=await state();
    assert.ok(deep.current!==null && deep.candidate!==null && Math.abs(deep.current-deep.candidate)<2,'refresh followed by opening the list reveals the active deep article');
    await key('ArrowUp','ArrowUp',38);await key('Enter','Enter',13);await activeArticle(ordered.at(-2));
    await persistedArticle(ordered.at(-2),sidebarRoot+'/.notelab-recovery/positions.json');
    await reload();await activeArticle(ordered.at(-2));await openList();await key('Enter','Enter',13);await activeArticle(ordered.at(-2));
    await key('f','KeyF',70,10);const focusedColumn=await evaluate('Module.editorInputArea');
    await openList();assert.ok(await reader(),'the article drawer accepts keys in focus writing');
    await key('Home','Home',36);await key('Escape','Escape',27);await activeArticle(ordered.at(-2));
    assert.deepEqual(await evaluate('Module.editorInputArea'),focusedColumn);
    await key('Escape','Escape',27);assert.notDeepEqual(await evaluate('Module.editorInputArea'),focusedColumn);
    pass('Enter selects the intended matching title, returns input to writing, and deep articles remain reachable through refresh and restart');
    await cdp('Emulation.setDeviceMetricsOverride',{width:390,height:844,deviceScaleFactor:2,mobile:true});
    await cdp('Emulation.setTouchEmulationEnabled',{enabled:true,maxTouchPoints:2});
    await reload();await activeArticle(ordered.at(-2));await pickArticle(sidebarDraft);
    await key('End','End',35,2);for(let i=0;i<4;i++)await key('ArrowLeft','ArrowLeft',37,8);
    await tap(47,69);await key('Home','Home',36);
    const phone=await until(async()=>{const s=await state(390);return s.excerpt.different>500&&s;},'phone shows distinct row excerpts');
    await screenshot('browser-writing-article-library-phone.png');
    await tap(345,420);await activeArticle(sidebarDraft);
    await cdp('Input.insertText',{text:'触屏选区'});await saved(draftPath,treeText(JSON.parse(before)).replace('原稿留字','触屏选区'));
    await key('z','KeyZ',90,2);await saved(draftPath,treeText(JSON.parse(before)));
    await tap(47,69);await key('Home','Home',36);
    const point=y=>({x:112,y,id:1,radiusX:2,radiusY:2,force:1});
    await cdp('Input.dispatchTouchEvent',{type:'touchStart',touchPoints:[point(650)]});
    for(const y of [602,554,506,458,410,362]){
        await cdp('Input.dispatchTouchEvent',{type:'touchMove',touchPoints:[point(y)]});await rendered();
    }
    await cdp('Input.dispatchTouchEvent',{type:'touchEnd',touchPoints:[]});await rendered();
    assert.equal(await title(),sidebarDraft+'.json — Note Lab','sliding the drawer leaves the active manuscript intact');
    await tap(112,178);await activeArticle(ordered[4]);
    await tap(47,69);await key('End','End',35);
    const lastRow=(await state(390)).candidate;assert.ok(lastRow!==null && lastRow>400);
    await tap(90,lastRow);await activeArticle(ordered.at(-1));
    assert.equal(await durable(siblingPath),siblingBytes);
    pass('Touch scrolling advances by four article rows without opening one, tapping opens the intended draft, and dismissing the drawer preserves the selected manuscript text');
    await key('p','KeyP',80,2);
    await cdp('Input.insertText',{text:'观察'});await rendered();
    const matches=ordered.filter(name=>name.includes('观察'));
    assert.equal(matches.length,40);
    for(let i=0;i<8;i++)await key('PageDown','PageDown',34);
    await key('ArrowUp','ArrowUp',38);await key('Enter','Enter',13);
    await activeArticle(matches.at(-2));
    pass('Quick Open pages through all 40 matching titles and opens a draft beyond the first eight rows');
    await key('p','KeyP',80,2);
    await cdp('Input.insertText',{text:'北岸 灯塔'});await rendered();
    await key('Enter','Enter',13);await activeArticle('北岸观察 · 灯塔');
    pass('Separated Chinese title fragments open the matching field note without its intervening words');
    proof.articleSidebar={articles:ordered.length,desktopTitle:twinInk.title,phoneTitle:phone.title,desktopExcerpt:twinInk.excerpt,phoneExcerpt:phone.excerpt,
        manuscriptBefore:beforeLandmark,manuscriptAfter:restoredLandmark,deepCurrent:deep.current,deepCandidate:deep.candidate};
}
