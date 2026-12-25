const $ = id => document.getElementById(id)
const defaults = {
  wind:55, water:48, breath:40, depth:38, glow:35, speed:1, ripple:true,
  particles:'fireflies', count:85, tint:'#ffdfaa', clock:false,
  audio:false, bars:true, fps:30, quality:1
}
const layers = ['wind','water','breath']
const mask = document.createElement('canvas')
const ink = mask.getContext('2d',{willReadFrequently:true})
const guide = $('guide').getContext('2d')
const view = $('view')
let player, photo, originalData, settings={...defaults}, layer=0, size=55, mode='play', stopped=false
let history=[], stroke, loading=false, native=false, saving=false, modified=false
let invisible=false
function status(text,error=false) {
  $('status').textContent=text
  $('status').classList.toggle('error',error)
}
function guard(fn) {
  return async (...args)=>{
    try { await fn(...args) }
    catch(error) { status(error.message,true) }
  }
}
function fit() {
  if(!photo) return
  const stage=$('stage')
  const scale=Math.min(stage.clientWidth/photo.width,stage.clientHeight/photo.height)
  view.style.width=photo.width*scale+'px'
  view.style.height=photo.height*scale+'px'
}
new ResizeObserver(fit).observe($('stage'))
function makeRange(parent,id,label,min,max,step) {
  const row=document.createElement('label')
  row.className='row range'
  row.innerHTML=label+'<input type="range" id="'+id+'" min="'+min+'" max="'+max+'" step="'+step+'"><output></output>'
  $(parent).append(row)
  $(id).oninput=()=>{
    const value=Number($(id).value)
    if(id==='size') size=value
    else change(id==='strength'?layers[layer]:id,value)
    row.querySelector('output').value=value
  }
}
makeRange('local','size','笔刷大小',5,220,1)
makeRange('local','strength','动效强度',0,100,1)
makeRange('local','speed','播放速度',.1,3,.1)
makeRange('motion','depth','鼠标视差',0,100,1)
makeRange('motion','glow','光照脉动',0,100,1)
makeRange('density','count','粒子数量',0,400,1)
function change(key,value) {
  settings[key]=value
  modified=!!photo
  $('audioHint').hidden=!settings.audio
  $('bars').disabled=!settings.audio
  if(photo) player.update(settings)
}
for(const key of ['clock','audio','bars','ripple','particles','tint','quality','fps']) {
  const el=$(key)
  el.oninput=()=>change(key,el.type==='checkbox'?el.checked:typeof defaults[key]==='number'?Number(el.value):el.value)
}
function syncControls(){
  for(const key of Object.keys(settings)) {
    if(!$(key)) continue
    if($(key).type==='checkbox') $(key).checked=settings[key]
    else $(key).value=settings[key]
  }
  $('size').value=size
  $('strength').value=settings[layers[layer]]
  for(const el of document.querySelectorAll('input[type=range]')) el.nextElementSibling.value=el.value
  $('audioHint').hidden=!settings.audio
  $('bars').disabled=!settings.audio
  for(const id of ['play','draw','erase','undo','clear','fill','pause','export','saveProject','apply','save']) {
    $(id).disabled=!photo||loading||saving||(id==='undo'&&!history.length)
  }
  for(const id of ['openImage','openProject','demo','library']) $(id).disabled=loading||saving
}
function setMode(next) {
  mode=next
  for(const id of ['play','draw','erase']) $(id).classList.toggle('selected',id===mode)
  view.classList.toggle('paint',mode!=='play')
  $('brush').hidden=true
  $('guide').hidden=mode==='play'
  player?.pause(stopped||mode!=='play'||document.hidden||invisible)
  if(photo&&mode!=='play') showMask()
}
function showMask(){
  guide.drawImage(photo,0,0,mask.width,mask.height)
  const pixels=guide.getImageData(0,0,mask.width,mask.height)
  const values=ink.getImageData(0,0,mask.width,mask.height).data
  const data=pixels.data
  for(let i=0;i<data.length;i+=4) {
    const weight=values[i+layer]/510
    data[i]*=1-weight
    data[i+1]=data[i+1]*(1-weight)+244*weight
    data[i+2]=data[i+2]*(1-weight)+198*weight
  }
  guide.putImageData(pixels,0,0)
}
function snapshot(){
  if(history.length>=10) history.shift()
  history.push(ink.getImageData(0,0,mask.width,mask.height))
  $('undo').disabled=false
}
function maskChanged(){
  modified=true
  player.mask(mask)
  if(mode!=='play') showMask()
}
for(const id of ['play','draw','erase']) $(id).onclick=()=>setMode(id)
for(const button of document.querySelectorAll('[data-layer]')) button.onclick=()=>{
  layer=Number(button.dataset.layer)
  for(const el of document.querySelectorAll('[data-layer]')) el.classList.toggle('selected',button===el)
  syncControls()
  if(photo) setMode('draw')
}
$('pause').onclick=()=>{
  stopped=!stopped
  $('pause').textContent=stopped?'播放':'暂停'
  setMode('play')
}
$('undo').onclick=()=>{
  if(!history.length) return
  ink.putImageData(history.pop(),0,0)
  maskChanged()
  syncControls()
}
function fillLayer(value) {
  snapshot()
  const pixels=ink.getImageData(0,0,mask.width,mask.height)
  for(let i=layer;i<pixels.data.length;i+=4) pixels.data[i]=value
  ink.putImageData(pixels,0,0)
  maskChanged()
  setMode(value?'play':'draw')
}
$('clear').onclick=()=>fillLayer(0)
$('fill').onclick=()=>fillLayer(255)
function move(event) {
  const rect=view.getBoundingClientRect()
  const x=(event.clientX-rect.left)/rect.width
  const y=(event.clientY-rect.top)/rect.height
  if(mode==='play') {
    player.input({type:'pointer',x,y,click:event.type==='pointerdown'})
    return
  }
  $('brush').hidden=false
  Object.assign($('brush').style,{left:x*100+'%',top:y*100+'%',width:size+'px',height:size+'px'})
  if(!stroke||event.pointerId!==stroke.id) return
  const px=x*mask.width, py=y*mask.height
  const radius=size*mask.width/rect.width/2
  const dx=px-stroke.x, dy=py-stroke.y
  const steps=Math.max(1,Math.ceil(Math.hypot(dx,dy)/Math.max(radius*.35,1)))
  const pixels=stroke.pixels
  for(let step=1;step<=steps;step++) {
    const cx=stroke.x+dx*step/steps,cy=stroke.y+dy*step/steps
    for(let row=Math.max(0,Math.floor(cy-radius));row<=Math.min(mask.height-1,cy+radius);row++) {
      for(let col=Math.max(0,Math.floor(cx-radius));col<=Math.min(mask.width-1,cx+radius);col++) {
        const distance=Math.sqrt((col-cx)**2+(row-cy)**2)/radius
        const alpha=Math.min(1,Math.max(0,(1-distance)*2))
        const i=(row*mask.width+col)*4+layer
        pixels.data[i]=mode==='erase'?Math.min(pixels.data[i],255*(1-alpha)):Math.max(pixels.data[i],255*alpha)
      }
    }
  }
  stroke.x=px
  stroke.y=py
  ink.putImageData(pixels,0,0)
  showMask()
}
view.onpointerdown=event=>{
  if(stroke||loading||event.button!==0) return
  if(mode!=='play') {
    snapshot()
    view.setPointerCapture(event.pointerId)
    const rect=view.getBoundingClientRect()
    stroke={id:event.pointerId,x:event.offsetX*mask.width/rect.width,y:event.offsetY*mask.height/rect.height,
      pixels:ink.getImageData(0,0,mask.width,mask.height)}
  }
  move(event)
}
view.onpointermove=move
view.onpointerleave=()=>{$('brush').hidden=true}
view.onlostpointercapture=()=>{if(stroke){stroke=null;maskChanged()}}
$('size').onchange=()=>{$('brush').hidden=true}
function decode(src) {
  const img=new Image()
  img.src=src
  return img.decode().then(()=>img)
}
function validate(options) {
  const result={...defaults}
  for(const key of Object.keys(defaults)) {
    const value=options?.[key]
    if(typeof value!==typeof defaults[key]) continue
    const control=layers.includes(key)?$('strength'):$(key)
    if(control.type==='range') result[key]=Math.max(+control.min,Math.min(+control.max,value))
    else if(control.tagName==='SELECT') {
      if([...control.options].some(o=>o.value===String(value))) result[key]=value
    } else if(key!=='tint'||/^#[a-f0-9]{6}$/i.test(value)) result[key]=value
  }
  return result
}
async function openImage(src,title,project,demo=false) {
  if(loading||saving) return
  if(modified&&!confirm('当前编辑尚未导出工程，确定要替换吗？')) return
  loading=true
  syncControls()
  try {
    const image=await decode(src)
    const scale=Math.min(1,4096/Math.max(image.width,image.height))
    const canvas=document.createElement('canvas')
    canvas.width=Math.max(1,Math.round(image.width*scale))
    canvas.height=Math.max(1,Math.round(image.height*scale))
    canvas.getContext('2d').drawImage(image,0,0,canvas.width,canvas.height)
    const savedMask=project?await decode(project.mask):null
    if(!player) player=createPlayer(view)
    const factor=768/Math.max(canvas.width,canvas.height)
    mask.width=$('guide').width=Math.max(1,Math.round(canvas.width*factor))
    mask.height=$('guide').height=Math.max(1,Math.round(canvas.height*factor))
    ink.fillStyle='black'
    ink.fillRect(0,0,mask.width,mask.height)
    if(savedMask) ink.drawImage(savedMask,0,0,mask.width,mask.height)
    if(demo) {
      const sea=ink.createLinearGradient(0,mask.height*.45,0,mask.height*.68)
      sea.addColorStop(0,'black')
      sea.addColorStop(1,'#00ff00')
      ink.fillStyle=sea
      ink.fillRect(0,0,mask.width,mask.height)
    }
    originalData=project&&scale===1?project.image:null
    settings=project?validate(project.options):{...defaults}
    photo=canvas
    $('title').value=String(title).slice(0,60)
    $('empty').hidden=true
    view.hidden=false
    history=[]
    stopped=false
    $('pause').textContent='暂停'
    fit()
    player.load(photo,mask,settings)
    setMode('play')
    status(photo.width+' × '+photo.height+'  ·  选择风吹、水波或呼吸，涂抹后点「预览」。')
    modified=false
  } finally { loading=false; syncControls() }
}
function openSaved(text){
  const match=text.match(/<script id="rb-project" type="application\/json">([\s\S]*?)<\/script>/)
  const project=JSON.parse(match?match[1]:text)
  if(project.version!==1||!/^data:image\/(jpeg|png);base64,/.test(project.image)||!/^data:image\/png;base64,/.test(project.mask)) throw Error('不支持的工程格式')
  return openImage(project.image,project.title,project)
}
const openFile=guard(async file=>{
  if(!file) return
  if(file.size>48*1024*1024) throw Error('文件太大，请选择 48 MB 以内的文件')
  if(/\.(rbscene|json|html)$/i.test(file.name)) return openSaved(await file.text())
  if(!/^image\/(jpeg|png|webp)$/.test(file.type)) throw Error('请选择 JPG、PNG、WebP 或导出的工程')
  const url=URL.createObjectURL(file)
  try { await openImage(url,file.name.replace(/\.[^.]+$/,'')) }
  finally { URL.revokeObjectURL(url) }
})
for(const type of ['Image','Project']) {
  const el=$(type.toLowerCase()+'File')
  $('open'+type).onclick=()=>el.click()
  el.onchange=()=>{openFile(el.files[0]);el.value=''}
}
document.ondragover=e=>e.preventDefault()
document.ondrop=e=>{e.preventDefault();openFile(e.dataTransfer.files[0])}
$('title').oninput=()=>{modified=!!photo}
$('demo').onclick=guard(()=>openImage('DEMO_URL','暮光海浪',null,true))
function serialize(){
  const title=$('title').value.trim()||'我的动态壁纸'
  const image=originalData??photo.toDataURL('image/jpeg',.95)
  const project={version:1,title,image,mask:mask.toDataURL(),options:settings}
  return JSON.stringify(project).replace(/</g,'\\u003c')
}
function html(){
  return '<!doctype html><html><meta charset="utf-8"><title>Rotating Black</title>'+
    '<style>body,canvas{margin:0;width:100%;height:100%;position:absolute;inset:0;background:transparent;overflow:hidden}html{background:black}</style>'+
    '<body><canvas class="surface"></canvas><canvas class="overlay"></canvas>'+
    '<script id="rb-project" type="application/json">'+serialize()+'<\/script>'+
    '<script>'+createPlayer.toString()+'\n'+runWallpaper.toString()+
    '\nrunWallpaper().catch(e=>{document.body.textContent=e.message;document.body.style.color="white";window.chrome?.webview?.postMessage({type:"sceneError"})})<\/script></body></html>'
}
function download(content,name,type) {
  const url=URL.createObjectURL(new Blob([content],{type}))
  const a=document.createElement('a')
  a.href=url
  a.download=name
  a.click()
  setTimeout(()=>URL.revokeObjectURL(url),60000)
}
$('saveProject').onclick=guard(()=>{
  download(serialize(),($('title').value||'wallpaper')+'.rbscene','application/json')
  modified=false
  status('工程可通过「打开工程」继续编辑。')
})
$('export').onclick=guard(()=>{
  download(html(),'index.html','text/html')
  status('将 index.html 放进单独的文件夹，在客户端「导入 → 网页」中选择该文件夹。')
})
function send(data){parent.postMessage({studio:true,...data},location.origin)}
function save(apply){
  if(!native||saving) return
  const thumb=document.createElement('canvas')
  thumb.width=320
  thumb.height=Math.max(1,Math.round(320*photo.height/photo.width))
  if(thumb.height>400) {thumb.height=400;thumb.width=Math.max(1,Math.round(400*photo.width/photo.height))}
  thumb.getContext('2d').drawImage(photo,0,0,thumb.width,thumb.height)
  const payload={title:$('title').value.trim()||'我的动态壁纸',resolution:photo.width+'x'+photo.height,
    html:html(),thumbnail:thumb.toDataURL('image/jpeg',.78),audio:settings.audio}
  saving=true
  syncControls()
  send({action:'save',apply,payload})
}
$('save').onclick=guard(()=>save(false))
$('apply').onclick=guard(()=>save(true))
$('library').onchange=()=>{if($('library').value)send({action:'load',id:$('library').value});$('library').value=''}
document.onvisibilitychange=()=>setMode(mode)
if(parent!==window) {
  document.body.classList.add('embedded')
  window.addEventListener('message',guard(async e=>{
    if(e.source!==parent||e.origin!==location.origin||!e.data?.studio) return
    const data=e.data
    if(data.action==='init') {
      invisible=!data.active
      native=data.native
      $('apply').hidden=$('save').hidden=!native
      $('library').hidden=!data.items.length
      $('library').replaceChildren(new Option('我的作品',''),...data.items.map(i=>new Option(i.title,i.id)))
      setMode(mode)
    } else if(data.action==='result') {
      saving=false
      syncControls()
      if(data.html) await openSaved(data.html)
      else {
        if(!data.error) modified=false
        status(data.error||'已保存到「我的壁纸」。再次保存会生成新版本副本。',!!data.error)
      }
    }
  }))
  send({action:'ready'})
}
function previewBeat(){
  if(!settings.audio||!photo||stopped||invisible||document.hidden||mode!=='play') return
  const time=performance.now()/1000
  const bands=Array.from({length:128},(_,i)=>Math.pow(.5+.5*Math.sin(10*time-i*.1),4)*Math.exp(-(i%64)/40))
  player.input({type:'spectrum',bands})
}
setInterval(previewBeat,50)
syncControls()
