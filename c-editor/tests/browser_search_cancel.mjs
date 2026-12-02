import assert from 'node:assert/strict';

// Observe real file opens in the isolated workspace. Reaching a later file
// requires additional application frames, so Escape can interrupt the scan.
export async function checkSearchCancel({root,evaluate,key,submit,rendered,until,activeArticle,proof,pass}) {
    const count=160,query='海图勘误终点',last='龘 Search 159';
    await evaluate(`(()=>{
        const prefix=${JSON.stringify(root+'/龘 Search ')};
        for(let i=0;i<${count};i++) {
            const text=i===${count-1}?${JSON.stringify(query)}:'沿岸手记';
            FS.writeFile(prefix+String(i).padStart(3,'0')+'.json',JSON.stringify({
                type:'doc',content:[{type:'paragraph',content:[{type:'text',text}]}]}));
        }
        window.searchReads=[];
        const open=FS.open;
        FS.open=function(...args) {
            const stream=open.apply(this,args);
            if(stream.path.startsWith(prefix)) searchReads.push(stream.path);
            return stream;
        };
        window.restoreSearchReads=()=>{FS.open=open;};
    })()`);
    try {
        const original=await evaluate('document.title');
        await key('p','KeyP',80,10);await submit(query);
        await until(()=>evaluate('searchReads.length>0'),'search starts reading the fixture articles');
        await key('Escape','Escape',27);
        const stopped=await evaluate('new Set(searchReads).size');
        assert.ok(stopped>0 && stopped<count,`canceled after ${stopped} of ${count} fixture articles`);
        await rendered();
        assert.equal(await evaluate('new Set(searchReads).size'),stopped);
        assert.equal(await evaluate('document.title'),original);
        assert.equal(await evaluate('document.activeElement.id'),'editor-input');

        await evaluate('searchReads.length=0');
        await key('p','KeyP',80,10);await submit(query);
        await until(()=>evaluate(`new Set(searchReads).size===${count}`),'second search visits the entire fixture');
        await rendered();await key('Enter','Enter',13);await activeArticle(last);
        proof.searchCancellation={fixtureArticles:count,readBeforeCancel:stopped};
        pass('Library search yields between articles, Escape stops further reads, and a new search opens the last matching draft');
    } finally {
        await evaluate('restoreSearchReads();delete window.restoreSearchReads;delete window.searchReads');
    }
}
