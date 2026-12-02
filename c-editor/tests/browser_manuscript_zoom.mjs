import assert from 'node:assert/strict';

// The reading fixture has a colored landmark near the top and an active
// selection several paragraphs off screen. Measure the actual rendered glyphs.
export async function checkManuscriptZoom({evaluate,key,chooseTool,paintedInk,selection,proof,pass}) {
    const viewport=()=>evaluate('[innerWidth,innerHeight,devicePixelRatio,visualViewport.scale,canvas.width,canvas.height]');
    const toolbar={x:14,y:10,width:106,height:28};
    const original=await paintedInk(),ui=await paintedInk(toolbar),pageSize=await viewport();
    assert.ok(original.rows>8 && ui.pixels>20,'both manuscript and toolbar samples contain rendered text');

    await evaluate(`window.zoomKeys=[];window.observeZoomKey=e=>{
        if((e.ctrlKey||e.metaKey) && ['Equal','Minus','Digit0'].includes(e.code))
            setTimeout(()=>zoomKeys.push([e.key,e.defaultPrevented]),0);
    };window.addEventListener('keydown',observeZoomKey,true)`);
    await chooseTool('zoomIn');
    await key('+','Equal',187,10);  // Ctrl+Shift+= on a US keyboard.
    await key('=','Equal',187,4);   // Cmd+=
    const enlarged=await paintedInk();
    assert.ok(enlarged.rows>=original.rows+3 && enlarged.pixels>original.pixels,
        `larger manuscript glyphs (default ${original.rows}px, zoomed ${enlarged.rows}px)`);
    assert.ok(enlarged.center!==null && Math.abs(enlarged.center-original.center)<22,
        'zoom preserves the manually scrolled reading line above the offscreen selection');
    assert.deepEqual(await paintedInk(toolbar),ui,'toolbar glyphs retain their size');
    assert.deepEqual(await viewport(),pageSize,'browser viewport and backing buffer retain their size');
    const selected=await evaluate(`(()=>{
        const data=new DataTransfer();
        document.activeElement.dispatchEvent(new ClipboardEvent('copy',{clipboardData:data,bubbles:true,cancelable:true}));
        return data.getData('text/plain');
    })()`);
    assert.equal(selected,selection,'the exact selected text survives reflow');

    await key('-','Minus',189,2);
    const reduced=await paintedInk();
    assert.ok(reduced.pixels<enlarged.pixels && reduced.pixels>original.pixels,'Ctrl+- reduces the enlarged text by a step');
    await key('0','Digit0',48,4);
    const reset=await paintedInk();
    assert.equal(reset.rows,original.rows,'Cmd+0 restores the default text size');
    assert.deepEqual(await evaluate(`window.removeEventListener('keydown',observeZoomKey,true);window.zoomKeys`),
        [['+',true],['=',true],['-',true],['0',true]],'manuscript shortcuts cancel native page zoom');
    proof.manuscriptZoom={defaultRows:original.rows,enlargedRows:enlarged.rows,resetRows:reset.rows,
        defaultY:original.center,enlargedY:enlarged.center};
    pass('Manuscript zoom resizes the painted text while keeping toolbar size, page zoom, reading position and selected text');
}
