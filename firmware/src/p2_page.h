// /p2: the page a second player opens to play on this Saturn from elsewhere (keyboard or a gamepad in the
// browser). Their buttons go to POST /api/p2?b=<hex>, the SMPC's bits with pressed = 1. They watch the game by
// a video call or a stream: the Link carries no picture.
#pragma once

static const char P2_PAGE[] = R"HTML(<!doctype html><html><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1"><title>SAROO Link · Player 2</title>
<style>body{margin:0;background:#14121c;color:#e8e4f4;font:16px system-ui,sans-serif;display:grid;place-items:center;min-height:100vh}
main{max-width:420px;padding:24px;text-align:center}h1{font-size:22px;margin:0 0 4px}p{color:#a39cba;margin:6px 0}
#pad{display:grid;grid-template-columns:repeat(4,1fr);gap:6px;margin:18px 0}#pad b{padding:10px 0;border-radius:8px;background:#26223a;font-weight:600}
#pad b.on{background:#f2c14e;color:#14121c}#state{font-size:14px}kbd{background:#26223a;border-radius:4px;padding:1px 5px}</style></head>
<body><main><h1>Player 2</h1><p id="state">Click here, then play.</p><div id="pad"></div>
<p><kbd>←↑↓→</kbd> D-pad · <kbd>Enter</kbd> Start · <kbd>Z X C</kbd> A B C · <kbd>A S D</kbd> X Y Z · <kbd>Q W</kbd> L R</p>
<p>Or a gamepad: plug it in and press a button.</p></main>
<script>
const B={Right:1<<15,Left:1<<14,Down:1<<13,Up:1<<12,Start:1<<11,A:1<<10,C:1<<9,B:1<<8,R:1<<7,X:1<<6,Y:1<<5,Z:1<<4,L:1<<3};
const KEYS={ArrowRight:'Right',ArrowLeft:'Left',ArrowDown:'Down',ArrowUp:'Up',Enter:'Start',KeyZ:'A',KeyX:'B',KeyC:'C',KeyA:'X',KeyS:'Y',KeyD:'Z',KeyQ:'L',KeyW:'R'};
const PADS={0:'A',1:'B',5:'C',2:'X',3:'Y',4:'Z',6:'L',7:'R',9:'Start',12:'Up',13:'Down',14:'Left',15:'Right'};
const pad=document.getElementById('pad'),state=document.getElementById('state');
for(const n of Object.keys(B)){const e=document.createElement('b');e.textContent=n;e.id='k'+n;pad.appendChild(e)}
let keys=0,sent=-1,busy=false,last=0;
function now(){let b=keys;for(const g of navigator.getGamepads?navigator.getGamepads():[]){if(!g)continue;
 g.buttons.forEach((x,i)=>{if(x.pressed&&PADS[i])b|=B[PADS[i]]});const[h,v]=g.axes;
 if(h>.5)b|=B.Right;if(h<-.5)b|=B.Left;if(v>.5)b|=B.Down;if(v<-.5)b|=B.Up}return b}
async function send(b){busy=true;try{const r=await fetch('/api/p2?b='+b.toString(16),{method:'POST'});
 state.textContent=r.ok?'Connected: playing as player 2.':'The Link says: '+await r.text()}catch(e){state.textContent='No answer from the Link.'}
 sent=b;last=Date.now();busy=false}
function tick(){const b=now();for(const n in B)document.getElementById('k'+n).classList.toggle('on',!!(b&B[n]));
 if(!busy&&(b!==sent||Date.now()-last>1000))send(b);requestAnimationFrame(tick)}
addEventListener('keydown',e=>{if(KEYS[e.code]){keys|=B[KEYS[e.code]];e.preventDefault()}});
addEventListener('keyup',e=>{if(KEYS[e.code]){keys&=~B[KEYS[e.code]];e.preventDefault()}});
addEventListener('blur',()=>keys=0);
tick();
</script></body></html>)HTML";
