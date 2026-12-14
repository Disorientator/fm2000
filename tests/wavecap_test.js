const W=require('../web/wavecap.js'); const sr=48000;
function rnd(seed){let s=seed;return()=>{s=(s*1664525+1013904223)>>>0;return s/4294967296;};}
const R=rnd(7); const nh=60; const A=[],P=[];
for(let k=1;k<=nh;k++){A.push((R()<0.3?0:1)*Math.pow(k,-0.8)*(0.5+R()));P.push(R()*2*Math.PI);}
function gen(amps,phs,f0,t0,secs,chain){const n=Math.floor(secs*sr),x=new Float32Array(n);for(let i=0;i<n;i++){let v=0;for(let k=0;k<amps.length;k++){let a=amps[k];if(chain)a*=chain.mag(k+1,f0);v+=a*Math.sin(2*Math.PI*(k+1)*f0*(i/sr+t0)+phs[k]+(chain?chain.ph(k+1,f0):0));}x[i]=v*0.2;}return x;}
// recording chain: high-pass 25 Hz, low-pass 9 kHz, a constant phase of 0.4 rad, and a 0.37 ms delay
const chain={mag:(k,f0)=>{const f=k*f0;return (f/Math.hypot(f,25))/Math.sqrt(1+Math.pow(f/9000,4));},ph:(k,f0)=>{const f=k*f0;return Math.atan2(25,f)-Math.atan(f/9000)*1.4+0.4-2*Math.PI*f*0.00037;}};
const f0=65.406*1.013;   // the unit is a little off pitch
const sawA=[],sawP=[];for(let k=1;k<=nh;k++){sawA.push(2/(Math.PI*k));sawP.push(Math.PI); } // rising ramp: -(2/pi) sin / k
const sawX=gen(sawA,sawP,f0,0.1234,1.5,chain), waveX=gen(A,P,f0,0.777,1.5,chain);
let est=W.estimateF0(sawX,sr,65.406); console.log('saw f0',est.toFixed(4),'true',f0.toFixed(4));
let est2=W.estimateF0(waveX,sr,65.406); console.log('wave f0',est2.toFixed(4));
const sH=W.harmonics(sawX,sr,est,100), wH=W.harmonics(waveX,sr,est2,100);
const ch=W.chainFromSaw(sH,100); const res=W.makePayload(wH,ch,est2,sr);
// compare with truth: amplitude ratios relative to the strongest, phase differences after removing a common time shift
const pl=res.payload; let kmax=0,amax=0;for(let k=1;k<=nh;k++)if(A[k-1]>amax){amax=A[k-1];kmax=k;}
let maxdb=0,maxph=0,cnt=0; const ref=(P[kmax-1]);
// truth in firmware convention: sin(k wt + phi_k), shift so harmonic kmax has phase 0 in the cosine series: phi_k - k*phi_kmax/kmax  (cos series phase = phi+... both shifted equally)
const trueRef=P[kmax-1]/kmax; 
for(let k=1;k<=nh;k++){ if(A[k-1]===0){ if(pl[1+k]) console.log('false harmonic',k,pl[1+k]); continue;} const code=pl[1+k]; if(!code){console.log('missing',k); continue;}
  const db=(code-255)*0.4 - 20*Math.log10(A[k-1]/amax); maxdb=Math.max(maxdb,Math.abs(db));
  let pe=((pl[1+W.MAXH+k]/256*2*Math.PI) - ((P[k-1]-k*trueRef) + (Math.PI/2 - Math.PI/2)) ); // firmware sine-series phase vs truth sine-series phase shifted so kmax -> same reference
  // measured payload references the strongest harmonic to cosine-phase 0 => sine phase pi/2 ; truth: shift so kmax has sine phase pi/2
  const tr=(P[k-1]-k*trueRef)+ (Math.PI/2); pe=(pl[1+W.MAXH+k]/256*2*Math.PI)-tr; pe=((pe+Math.PI)%(2*Math.PI)+2*Math.PI)%(2*Math.PI)-Math.PI; maxph=Math.max(maxph,Math.abs(pe)); cnt++; }
console.log('harmonics',res.harmonics,'checked',cnt,'max amplitude error %.2f dB'.replace('%.2f',maxdb.toFixed(2)),);
let r2=0;for(let k=1;k<=nh;k++)r2+=A[k-1]*A[k-1]/2; const sawr=Math.sqrt(0.5*(function(){let s=0;for(let j=1;j<=100;j++)s+=Math.pow(2/(Math.PI*j),2);return s;})()); console.log('level dB',res.rmsDb.toFixed(2),'true',(20*Math.log10(Math.sqrt(r2)/ (Math.sqrt(0.5*(function(){let s=0;for(let j=1;j<=100;j++)s+=Math.pow(2/(Math.PI*j),2);return s;})())))).toFixed(2));
// time-domain check: rebuild both waves (256 points) and compare at the best cyclic shift and polarity
function table(amp,phs){const t=new Float64Array(256);for(let k=0;k<amp.length;k++){if(!amp[k])continue;for(let i=0;i<256;i++)t[i]+=amp[k]*Math.sin(2*Math.PI*(k+1)*i/256+phs[k]);}return t;}
const ta=[],tp=[];for(let k=1;k<=100;k++){const c=pl[1+k];ta.push(c?Math.pow(10,(c-255)*0.4/20):0);tp.push(pl[1+W.MAXH+k]/256*2*Math.PI);}
const tT=table(A,P), tM=table(ta,tp);
function nrm(t){let e=0;for(const v of t)e+=v*v;return Math.sqrt(e);}
let best=-2;for(let s=0;s<256;s++){let c=0;for(let i=0;i<256;i++)c+=tT[i]*tM[(i+s)%256];best=Math.max(best,c/(nrm(tT)*nrm(tM)));}
console.log('waveform correlation at the best shift: %s'.replace('%s',best.toFixed(5)));

if(best<0.999||maxdb>0.5||res.harmonics<55){console.log('FAIL');process.exit(1);}console.log('OK');

// ---- a wave that repeats every two cycles (partials at half-integer multiples of the note frequency) ----
{
  const R2=rnd(11), nj=70, A2=[], P2=[]; for(let j=1;j<=nj;j++){A2.push((R2()<0.35?0:1)*Math.pow(j,-0.7)*(0.5+R2()));P2.push(R2()*2*Math.PI);}
  const f0b=130.813*1.01, sawA2=[],sawP2=[];for(let k=1;k<=60;k++){sawA2.push(2/(Math.PI*k));sawP2.push(Math.PI);}
  const sawXb=gen(sawA2,sawP2,f0b,0.2,1.5,chain), waveX2=gen(A2,P2,f0b/2,0.31,3.0,chain);
  const f=W.estimateF0(sawXb,sr,130.813), chn=W.chainFromSaw(W.harmonics(sawXb,sr,f,100),100);
  const isTwo=W.detectTwo(waveX2,sr,W.estimateF0(waveX2,sr,130.813)), isOne=W.detectTwo(waveX,sr,est2);
  console.log('two-cycle wave detected:',isTwo,' one-cycle wave detected as two-cycle:',isOne);
  const r2=W.measureWave(waveX2,sr,130.813,chn); const q=r2.payload;
  const tp=[],ta=[];for(let k=1;k<=100;k++){const c=q[1+k];ta.push(c?Math.pow(10,(c-255)*0.4/20):0);tp.push(q[1+W.MAXH+k]/256*2*Math.PI);}
  const tTrue=table(A2,P2), tMeas=table(ta,tp); let b2=-2;
  for(let s=0;s<256;s++){let c=0;for(let i=0;i<256;i++)c+=tTrue[i]*tMeas[(i+s)%256];b2=Math.max(b2,c/(nrm(tTrue)*nrm(tMeas)));}
  console.log('flag',q[W.PAYLOAD-1],'two-cycle table correlation',b2.toFixed(5));
  if(!isTwo||isOne||q[W.PAYLOAD-1]!==1||b2<0.99){console.log('FAIL');process.exit(1);} console.log('OK (two-cycle)');
}
