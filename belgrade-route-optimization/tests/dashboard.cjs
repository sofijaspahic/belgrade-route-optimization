// Optional browser regression test. Run from the repository root with playwright-core and Chrome.
const {chromium}=require('playwright-core'), {pathToFileURL}=require('url'), assert=require('node:assert/strict');
(async()=>{
 const b=await chromium.launch({channel:'chrome',headless:true});
 try{
 const p=await b.newPage({viewport:{width:1920,height:1080},offline:true,reducedMotion:'reduce'});
 p.setDefaultTimeout(8000);
 const errors=[];
 p.on('pageerror',e=>errors.push(e.message));p.on('console',m=>{if(m.type()==='error')errors.push(m.text().slice(0,190))});
 p.on('request',req=>{if(/^https?:/.test(req.url()))errors.push(req.url())});
 const sel=s=>p.locator(s), click=async s=>sel(s).click(), go=async id=>click('#nav [data-go='+id+']');
 const btn=async name=>sel('section.on').getByRole('button',{name,exact:true}).click();
 const check=async name=>{
   await p.waitForTimeout(120);
   const [w,h,msg]=await p.evaluate(()=>{let m=document.querySelector('main'); return [m.scrollWidth-m.clientWidth,m.scrollHeight-m.clientHeight,m.innerText.match(/NaN|undefined|Nedostaje|Infinity|ne može da se prikaže/)?.[0]]});
   if(w||h||msg)console.log(name,w,h,msg);
   assert(!msg&&!w&&!h&&!errors.length,name+JSON.stringify(errors));
 };
 const has=async s=>assert((await sel('section.on').innerText()).includes(s),'missing '+s);
 await p.goto(pathToFileURL(process.argv[2]||'dashboard/index.html').href);
 await p.evaluate(()=>document.fonts.ready);
 await check('overview');
 for(let val of ['6,42×','79,37%','38,35%','69,17%','9,91×'])await has(val);
 const summary=await p.evaluate(()=>Boolean(DATA.summaryOnly));
 if (summary) {
   assert.equal(await sel('video, #simulation, .on canvas:visible').count(),0);
   await click('.duration-panel');
   await has('63,31');
   await btn('Rute i algoritmi');
 } else {
 await go('simulation');
 for(let d of ['Niska','Visoka','Srednja']){
   await btn(d);await btn('Pokreni');await p.waitForTimeout(370);await btn('Pauza');
   const line=sel('input[type=range]');assert(+await line.inputValue()>0);
   await line.fill('300');assert.equal(await line.inputValue(),'300');await btn('Početak');assert.equal(await line.inputValue(),'0');
 }
 await check('simulation');
 await btn('Lokalno kretanje (RVO2 i ORCA)');
 await p.waitForFunction(()=>[...document.querySelectorAll('video')].filter(v=>v.currentTime>0).length===2);
 await check('rvo2');await btn('Grad i tura');
 }
 await go('hpc');await check('hpc');
 for(let n of ['28','112','280']){await btn(n);for(let t of ['Monte Karlo blok','Ceo ogled']){await btn(t);await check(n+t);}}
 await btn('Slabo');await has('Niti');await check('weak');await btn('Jako');
 await sel('.on .flip').first().click();await has('Izvor');await sel('.on .flip').first().click();
 await go('risk');await check('risk');for(let v of ['79,37%','−0,58%','18,27%','−33,29%','−6,94%','18,05%'])await has(v);
 await btn('Poređenje');await check('means');await btn('Greška');await check('mc');await btn('Kašnjenje');await btn('CVaR');await check('cvar');
 await btn('Raspodela i rizik');await check('hist');await btn('Stratifikovani');
 await btn('Adaptivno');await check('adaptive');await has('46,96%');await has('5/5');await btn('20');await has('3/5');
 await go('routes');await check('routes');
 for(let name of ['Početna ruta','Najbliži sused','2-opt','Potpuna pretraga'])await btn(name);
 if(summary) assert.equal(await sel('.ranks path').count(),5);
 else {await btn('Pusti obilazak'); await p.waitForTimeout(300); await btn('Pauza');}
 await btn('3');await check('map3');await btn('5');await btn('Uticaj rizika');
 for(let l of ['0','0,5','1','2']){await sel('.on .field').last().getByRole('button',{name:l,exact:true}).click();await check('lambda'+l)}
 await sel('.on .tabs').getByText('Puni simulator').click();await check('direct');await has('63,31');await has('38,35%');
 await go('methodology');await check('methodology');await has('69.668');
 for(let m of ['standard','extended']){
 await Promise.all([p.waitForEvent('load'),sel('#campaign').selectOption(m)]);
 await go('overview');await check(m);await has(m==='standard'?'5,59×':'6,42×');
 await go('hpc');assert.equal(await sel('#sizes button').count(),m==='standard'?2:3);await btn('Slabo');await check(m+'weak');
 await go('risk');await has(m==='standard'?'76,21%':'79,37%');await btn('Adaptivno');await check(m+'adapt');
 }
 await click('#present');for(let i=0;i<8;i++){if(i)await p.keyboard.press('ArrowRight');await check('step'+i)}
 await has('6,42×');await p.keyboard.press('ArrowLeft');await has('63,31');await click('#leave');assert(!await sel('body.present').count());assert(!errors.length,JSON.stringify(errors));console.log('OK',b.version());
 }finally{await b.close()}
})().catch(e=>{console.error(e);process.exitCode=1})
