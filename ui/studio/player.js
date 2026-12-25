// This function is also embedded verbatim in the exported, offline wallpaper.
function createPlayer(root) {
  const surface = root.querySelector('.surface')
  const overlay = root.querySelector('.overlay')
  const ctx = overlay.getContext('2d')
  const gl = surface.getContext('webgl', { alpha:false, antialias:false, depth:false })
  if (!gl) throw Error('WebGL 不可用，请开启硬件加速后重试')
  const program = gl.createProgram()
  function shader(type, source) {
    const unit = gl.createShader(type)
    gl.shaderSource(unit, source)
    gl.compileShader(unit)
    if (!gl.getShaderParameter(unit, gl.COMPILE_STATUS)) throw Error(gl.getShaderInfoLog(unit))
    gl.attachShader(program, unit)
    gl.deleteShader(unit)
  }
  shader(gl.VERTEX_SHADER, `
    attribute vec2 pos;
    varying vec2 uv;
    void main(){
      uv = vec2(pos.x, -pos.y)*0.5+0.5;
      gl_Position = vec4(pos,0.,1.);
    }`)
  shader(gl.FRAGMENT_SHADER, `
    precision highp float;
    varying vec2 uv;
    uniform sampler2D photo, mask;
    uniform vec2 crop, cursor, hit;
    uniform float t, aspect, wind, water, breath, depth, glow, bass, age;
    void main(){
      vec2 p = (uv-.5)*crop + .5;
      vec3 weight = texture2D(mask,p).rgb;
      vec2 offset = vec2(0.);
      float breeze = sin(t*1.67+p.y*9.) + .38*sin(t*2.4+p.x*11.+p.y*16.);
      offset.x += weight.r * wind * .016 * breeze;
      float wave = sin(122.*p.y+2.4*t+3.*sin(7.*p.x+t)) + .48*sin(220.*p.y-3.1*t);
      offset += weight.g * water * vec2(.009*wave,.004*cos(91.*p.y+t*1.6+7.*p.x));
      offset += weight.b * breath * (p-vec2(.5,.68)) * .033 * sin(t*1.75);
      vec2 delta = (uv-hit)*vec2(aspect,1.);
      float radius = length(delta);
      float pulse = exp(-36.*abs(radius-.42*age)-1.7*age);
      offset += .022*pulse*sin(76.*(radius-.42*age))*delta/max(radius,.001);
      p = .5+(p-.5)*(1.-.046*depth)+cursor*.021*depth;
      vec3 color = texture2D(photo,clamp(p+offset,0.,1.)).rgb;
      float light = smoothstep(.35,1.,dot(color,vec3(.299,.587,.114)));
      color += color * (glow*(.18+.10*sin(t*1.3))*light + bass*.36);
      gl_FragColor = vec4(color,1.);
    }`)
  gl.linkProgram(program)
  if (!gl.getProgramParameter(program,gl.LINK_STATUS)) throw Error(gl.getProgramInfoLog(program))
  gl.useProgram(program)
  const vertices = gl.createBuffer()
  gl.bindBuffer(gl.ARRAY_BUFFER,vertices)
  gl.bufferData(gl.ARRAY_BUFFER,new Float32Array([-1,-1,3,-1,-1,3]),gl.STATIC_DRAW)
  const pos = gl.getAttribLocation(program,'pos')
  gl.enableVertexAttribArray(pos)
  gl.vertexAttribPointer(pos,2,gl.FLOAT,false,0,0)
  const uniforms = {}
  for (const name of ['photo','mask','crop','cursor','hit','t','aspect','wind','water','breath','depth','glow','bass','age']) {
    uniforms[name] = gl.getUniformLocation(program,name)
  }
  const textures = [gl.createTexture(),gl.createTexture()]
  function upload(index,source) {
    gl.activeTexture(gl.TEXTURE0+index)
    gl.bindTexture(gl.TEXTURE_2D,textures[index])
    gl.texParameteri(gl.TEXTURE_2D,gl.TEXTURE_MIN_FILTER,gl.LINEAR)
    gl.texParameteri(gl.TEXTURE_2D,gl.TEXTURE_MAG_FILTER,gl.LINEAR)
    gl.texParameteri(gl.TEXTURE_2D,gl.TEXTURE_WRAP_S,gl.CLAMP_TO_EDGE)
    gl.texParameteri(gl.TEXTURE_2D,gl.TEXTURE_WRAP_T,gl.CLAMP_TO_EDGE)
    gl.texImage2D(gl.TEXTURE_2D,0,gl.RGBA,gl.RGBA,gl.UNSIGNED_BYTE,source)
    if (gl.getError() !== gl.NO_ERROR) throw Error('图片纹理加载失败，请减小图片尺寸')
  }
  gl.uniform1i(uniforms.photo,0)
  gl.uniform1i(uniforms.mask,1)
  let settings, ratio, clock=0, last=0, next=0, frame=0, paused=false, dirty=true
  let x=0,y=0,tx=0,ty=0,hitX=0,hitY=0,age=10,bass=0,energy=0,hostFps=120
  const spectrum = new Float32Array(64)
  const dots = Array.from({length:400},()=>({
    x:Math.random(),y:Math.random(),speed:.45+Math.random(),size:.45+Math.random()
  }))
  function input(data) {
    if (data.type==='pointer') {
      tx=data.x*2-1
      ty=data.y*2-1
      if (data.click && settings?.ripple) { hitX=data.x; hitY=data.y; age=0 }
    } else if (data.type==='spectrum' && settings?.audio && data.bands?.length===128) {
      energy=0
      for(let i=0;i<64;i++) {
        spectrum[i]=(data.bands[i]+data.bands[i+64])*.5
        if(i<8) energy+=spectrum[i]/8
      }
    } else if (data.type==='fps') hostFps=Math.max(1,data.value)
  }
  function drawParticles(w,h) {
    ctx.clearRect(0,0,w,h)
    const type=settings.particles
    ctx.fillStyle=settings.tint
    ctx.strokeStyle=settings.tint
    const scale=Math.max(.55,h/700)
    if(type!=='none') for(let i=0;i<settings.count;i++) {
      const dot=dots[i]
      const drift=clock*dot.speed
      const px=((dot.x+.08*Math.sin(drift*.42+i)+1)%1)*w
      const py=((dot.y+drift*(type==='rain'?.62:type==='snow'?.075:-.035))%1+1)%1*h
      const size=dot.size*scale*(1+bass)
      ctx.globalAlpha=.55+.32*Math.sin(i+drift*2)
      ctx.beginPath()
      if(type==='rain') {
        ctx.lineWidth=scale
        ctx.moveTo(px,py)
        ctx.lineTo(px-3*size,py+15*size)
        ctx.stroke()
      } else {
        ctx.arc(px,py,size*1.65,0,Math.PI*2)
        ctx.fill()
        if(type==='fireflies') {
          ctx.globalAlpha*=.18
          ctx.beginPath()
          ctx.arc(px,py,size*5,0,Math.PI*2)
          ctx.fill()
        }
      }
    }
    ctx.globalAlpha=1
    if(settings.audio && settings.bars) {
      const step=w*.56/64
      for(let i=0;i<64;i++) {
        ctx.fillRect(w*.22+i*step,h*.91,step*.68,-spectrum[i]*h*.2)
      }
    }
    if(settings.clock) {
      ctx.font='300 '+Math.round(h*.095)+'px Segoe UI, sans-serif'
      ctx.textAlign='center'
      ctx.shadowColor='#0009'
      ctx.shadowBlur=15
      ctx.fillText(new Date().toLocaleTimeString('zh-CN',{hour:'2-digit',minute:'2-digit',hour12:false}),w*.5,h*.22)
      ctx.shadowBlur=0
    }
  }
  function paint() {
    const factor=Math.min(2,devicePixelRatio||1)*settings.quality
    const w=Math.max(1,Math.round(root.clientWidth*factor))
    const h=Math.max(1,Math.round(root.clientHeight*factor))
    if(w!==surface.width||h!==surface.height) {
      surface.width=overlay.width=w
      surface.height=overlay.height=h
    }
    gl.viewport(0,0,w,h)
    gl.uniform2f(uniforms.crop,Math.min(1,w/h/ratio),Math.min(1,ratio*h/w))
    gl.uniform2f(uniforms.cursor,x,y)
    gl.uniform2f(uniforms.hit,hitX,hitY)
    gl.uniform1f(uniforms.aspect,w/h)
    gl.uniform1f(uniforms.age,age)
    gl.uniform1f(uniforms.t,clock)
    gl.uniform1f(uniforms.bass,bass)
    for(const name of ['wind','water','breath','depth','glow']) gl.uniform1f(uniforms[name],settings[name]/100)
    gl.drawArrays(gl.TRIANGLES,0,3)
    drawParticles(w,h)
    dirty=false
  }
  function tick(now) {
    frame=0
    if(!settings) return
    if(dirty||now>=next-.5) {
      const dt=last?Math.min(.1,(now-last)/1000):0
      const step=1000/Math.min(settings.fps,hostFps)
      next=next>0 && Math.abs(next-now)<step ? next+step : now+step
      last=now
      if(!paused) {
        clock+=dt*settings.speed
        age+=dt
        const blend=1-Math.exp(-dt*7)
        x+=(tx-x)*blend
        y+=(ty-y)*blend
        bass+=((settings.audio?energy:0)-bass)*(1-Math.exp(-dt*14))
        energy*=Math.exp(-dt*4)
        for(let i=0;i<64;i++) spectrum[i]*=Math.exp(-dt*2)
      }
      paint()
    }
    if(!paused) frame=requestAnimationFrame(tick)
  }
  function invalidate() {
    dirty=true
    if(!frame) frame=requestAnimationFrame(tick)
  }
  function pause(value) {
    if(paused===value) return
    paused=value
    if(frame) cancelAnimationFrame(frame)
    last=next=frame=0
    if(!paused) invalidate()
  }
  new ResizeObserver(invalidate).observe(root)
  return {
    input,pause,
    load(image,mask,options) {
      upload(0,image)
      upload(1,mask)
      ratio=image.width/image.height
      settings=options
      clock=last=next=0
      invalidate()
    },
    update(options) { settings=options; invalidate() },
    mask(source) { upload(1,source); invalidate() }
  }
}

async function runWallpaper() {
  const project=JSON.parse(document.getElementById('rb-project').textContent)
  const player=createPlayer(document.body)
  let hostPaused=false
  function sync(){player.pause(hostPaused||document.hidden)}
  window.__wallpaperPause=()=>{hostPaused=true;sync()}
  window.__wallpaperResume=()=>{hostPaused=false;sync()}
  document.addEventListener('visibilitychange',sync)
  window.chrome?.webview?.addEventListener('message',e=>player.input(e.data))
  function pointer(e) {
    player.input({type:'pointer',x:e.clientX/innerWidth,y:e.clientY/innerHeight,click:e.type==='pointerdown'})
  }
  addEventListener('pointermove',pointer)
  addEventListener('pointerdown',pointer)
  const load=async src=>{const img=new Image();img.src=src;await img.decode();return img}
  const [image,mask]=await Promise.all([load(project.image),load(project.mask)])
  player.load(image,mask,project.options)
  sync()
  requestAnimationFrame(()=>window.chrome?.webview?.postMessage({type:'sceneReady'}))
}
