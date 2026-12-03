// CSS-point hit targets on the production SDL tools sheet. Browser workflows
// use real clicks so file choosers and clipboard commands retain user activation.
const tabs=['text','paragraph','edit','article','publish'];
const buttons={
    bold:['text',0],zoomIn:['text',7],columnWidth:['text',10],lineSpacing:['text',11],
    save:['article',2],delete:['article',7],lineUpper:['article',9],lineLower:['article',11],theme:['article',12],
    synopsis:['article',13],lineMarker:['article',14],back:['article',15],forward:['article',16],material:['article',17],listStats:['article',18],saveExcerpt:['article',19],savedFilters:['article',20],sentenceFocus:['article',21],
    preview:['publish',0],json:['publish',1],markdown:['publish',4],html:['publish',5],image:['publish',6],
    imageAlt:['publish',7],imageCaption:['publish',8],imageWidth:['publish',9],epub:['publish',10],collection:['publish',11],word:['publish',12]
};

export function toolsTargets(width,height) {
    const compact=width<700,slot=(width-16)/4;
    const button=width<360?{x:8+2*slot,w:slot-4}:{x:width-176,w:76};
    const panelWidth=Math.min(452,width-16);
    const x=Math.max(8,Math.min(width-panelWidth-8,button.x+button.w-panelWidth));
    const bottom=height-8;
    const y=Math.max(8,Math.min(compact?101:55,bottom-104));
    const header=Math.min(51,(bottom-y)/2);
    const pad=Math.min(8,(bottom-y)*.07);
    const inner=panelWidth-16;
    const item=index=>[x+8+(index%2+.5)*inner/2,y+header+(Math.floor(index/2)+.5)*44];
    return {
        open:[button.x+button.w/2,24],
        tab:name=>[x+8+(tabs.indexOf(name)+.5)*inner/5,y+header/2],
        item,
        indicator:index=>{
            const [cx,cy]=item(index);
            return {x:cx+inner/4-22,y:cy-6,width:16,height:14};
        },
        listBottom:bottom-pad
    };
}

export function browserTools(evaluate,click) {
    return async function choose(name) {
        const [width,height]=await evaluate('[canvas.clientWidth,canvas.clientHeight]');
        const targets=toolsTargets(width,height),[tab,index]=buttons[name];
        await click(...targets.open);await click(...targets.tab(tab));await click(...targets.item(index));
    };
}
