import assert from 'node:assert/strict';

// Delay delivery after Chromium stamped the release. The input remains a 60 ms
// physical tap even when the renderer handles it after the long-press deadline.
export async function timedTouchTap(cdp,evaluate,x,y,deliveryDelay) {
    await evaluate(`(()=>{const trace=window.shortTouch={};
        window.addEventListener('pointerdown',e=>{trace.down=e.timeStamp;trace.hasFocus=document.hasFocus();},{capture:true,once:true});
        window.addEventListener('pointerup',e=>{
            trace.up=e.timeStamp;trace.visible=document.visibilityState;
            const begin=performance.now();while(performance.now()-begin<${deliveryDelay}){}
            trace.releaseDelay=performance.now()-begin;
        },{capture:true,once:true});
    })()`);
    await cdp('Input.dispatchTouchEvent',{type:'touchStart',touchPoints:[{x,y,id:1,radiusX:2,radiusY:2,force:1}]});
    const release=await evaluate(`new Promise(r=>{const ms=shortTouch.down+60;
        setTimeout(()=>r((performance.timeOrigin+ms)/1000),Math.max(0,ms-performance.now()));})`);
    await cdp('Input.dispatchTouchEvent',{type:'touchEnd',touchPoints:[],timestamp:release});
    const contact=await evaluate('shortTouch');
    assert.ok(Math.abs(contact.up-contact.down-60)<=10,'Chromium stamped a 60 ms tap '+JSON.stringify(contact));
    assert.ok(contact.releaseDelay>=deliveryDelay && contact.visible==='visible'&&contact.hasFocus);
    return contact;
}
