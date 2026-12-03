import assert from 'node:assert/strict';
import {toolsTargets} from './browser_tools.mjs';

export async function checkSelectSentence({cdp,evaluate,rendered,reload,activeArticle,key,tap,click,saved,durable,screenshot,pass,proof}){
    const title='涨潮记录',relative='.notelab-restored/choose-sentence',root='/notes/'+relative,path=root+'/'+title+'.json';
    const english='Dr. Lin logged 3.14 metres.',chinese='“潮线回稳了！”',neighbor='  The tide is rising.';
    const lead='Notes.  ',gap='　 ',body=lead+english+gap+chinese+neighbor;
    const span=(text,marks)=>marks?{type:'text',text,marks}:{type:'text',text};
    const source={type:'doc',content:[{type:'paragraph',content:[
        span(lead+english+gap+'“'),span('潮线',[{type:'bold'}]),span('回稳了！”'+neighbor)
    ]}]};
    const metrics=(w,h,mobile)=>cdp('Emulation.setDeviceMetricsOverride',{width:w,height:h,deviceScaleFactor:1,mobile});
    await cdp('Emulation.setTouchEmulationEnabled',{enabled:false});await metrics(1100,760,false);
    await evaluate(`new Promise((resolve,reject)=>{FS.mkdirTree(${JSON.stringify(root)});
        FS.writeFile(${JSON.stringify(path)},${JSON.stringify(JSON.stringify(source))});
        FS.writeFile('/notes/.notelab-recovery/active.txt',${JSON.stringify(relative)});FS.syncfs(false,e=>e?reject(e):resolve());})`);
    await reload();await activeArticle(title);
    const selection=()=>evaluate(`(()=>{const transfer=new DataTransfer();
        document.activeElement.dispatchEvent(new ClipboardEvent('copy',{clipboardData:transfer,bubbles:true,cancelable:true}));
        return transfer.getData('text/plain');})()`);
    async function caret(index){
        await key('Home','Home',36,2);
        for(let i=0;i<index;i++)await key('ArrowRight','ArrowRight',39);
    }
    async function selectFromTools(w,h,activate){
        const ui=toolsTargets(w,h);
        await activate(...ui.open);await activate(...ui.tab('edit'));await activate(...ui.item(7));
    }
    await caret(lead.length+english.indexOf('3.14')+1);
    await selectFromTools(1100,760,click);assert.equal(await selection(),english);
    await selectFromTools(1100,760,click);assert.equal(await selection(),english,'repeating the command keeps the same sentence');
    await cdp('Input.insertText',{text:'At noon.'});await saved(path,body.replace(english,'At noon.'));
    await key('z','KeyZ',90,2);await saved(path,body);
    await metrics(320,640,true);await cdp('Emulation.setTouchEmulationEnabled',{enabled:true,maxTouchPoints:2});await rendered();
    await caret(lead.length+english.length+gap.length+2);
    await selectFromTools(320,640,tap);assert.equal(await selection(),chinese);
    await screenshot('browser-writing-selected-sentence-phone.png');
    await cdp('Input.insertText',{text:'潮水落了。'});await saved(path,body.replace(chinese,'潮水落了。'));
    await key('z','KeyZ',90,2);await saved(path,body);
    const restored=JSON.parse(await durable(path));
    assert.ok(restored.content[0].content.some(run=>run.text==='潮线'&&run.marks?.some(m=>m.type==='bold')),'undo retains inline bold across the selected sentence');
    await reload();await activeArticle(title);await saved(path,body);
    await cdp('Emulation.setTouchEmulationEnabled',{enabled:false});await metrics(1100,760,false);
    proof.selectedSentence={desktop:english,phone:chinese,gap,preservesBold:true};
    pass('Select Sentence keeps abbreviations, decimals and closing quotes together on desktop and touch, leaves adjacent spacing in place, and round-trips rich text through undo and reload');
}
