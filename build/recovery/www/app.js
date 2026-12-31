'use strict'
const $ = id => document.getElementById(id)
const step = 4*1024*1024
let busy = false, polling = false

async function api(action, headers, body) {
  const options = headers ? {method:'POST',headers:{'X-OC200-Recovery':'1',...headers},body} : {}
  const response = await fetch('/cgi-bin/api?'+action,{...options,cache:'no-store'})
  const text = (await response.text()).trim()
  if (!response.ok) throw Error(text || `HTTP ${response.status}`)
  if (headers && action !== 'reboot' && text !== (action==='chunk' ? String(Number(headers['X-Offset'])+body.size) : 'OK')) {
    throw Error('Phản hồi không đầy đủ. Kiểm tra nhật ký trước khi tiếp tục.')
  }
  return text
}
function node(tag,text) {
  const el = document.createElement(tag)
  el.textContent = text
  return el
}
function bytes(n) {
  const unit = n>=2**30 ? 3 : n>=2**20 ? 2 : n>=1024 ? 1 : 0
  return (n/1024**unit).toLocaleString('vi',{maximumFractionDigits:2})+' '+['B','KiB','MiB','GiB'][unit]
}
function controls(safe,active) {
  $('inputs').disabled = busy || active || !safe
  $('cancel').hidden = busy || !active
  $('backup').disabled = $('reboot').disabled = busy || active
}
async function refresh() {
  if (polling) return
  polling = true
  try {
    const rows = (await api('status')).split('\n').map(s=>s.split(' '))
    const value = key => rows.find(r=>r[0]===key)?.[1]
    const storage = rows.find(r=>r[0]==='storage')
    const t = Number(value('uptime'))
    const facts = [['Linux',value('kernel')],['Đã chạy',`${Math.floor(t/3600)} giờ ${Math.floor(t/60)%60} phút`],
      ['RAM khả dụng',bytes(value('MemAvailable')*1024)+' / '+bytes(value('MemTotal')*1024)],
      ['eMMC '+storage[1],bytes(storage[2]*512)]]
    $('facts').replaceChildren(...facts.map(([name,text])=>{
      const item=node('div',name); item.append(node('strong',text)); return item
    }))
    $('ports').replaceChildren()
    for (const [,name,state,speed,mac,rx,tx,rxErr,txErr] of rows.filter(r=>r[0]==='net')) {
      const row=node('div',''); row.className='port'
      const up=state==='up'
      if (['swp1','swp2'].includes(name)) $(name).classList.toggle('up',up)
      const link=node('span',up ? `● ${speed} Mb/s` : '○ Mất liên kết')
      if (up) link.className='up'
      const addresses=rows.filter(r=>r[0]==='addr' && r[1]===name).map(r=>r[2])
      const mode = name==='swp1' ? 'DHCP + SLAAC' : name==='swp2' ? 'IP tĩnh' : ''
      if (name==='swp2' && !addresses.length) addresses.push('Chưa nhận 172.16.0.100/24 và fc00::100/64')
      row.append(node('b',name),link,node('span',[mode,...addresses].filter(Boolean).join(' · ')),
        node('span',`↓ ${bytes(rx)} ↑ ${bytes(tx)} · Lỗi RX/TX: ${rxErr}/${txErr}`))
      row.title=mac; $('ports').append(row)
    }
    const safe=value('safe')==='yes', active=value('active')
    $('connection').textContent='Đã kết nối · '+new Date().toLocaleTimeString('vi')
    $('safety').textContent=active ? `Đang ghi hoặc chưa hoàn tất: ${active}. Không tắt nguồn.` :
      safe ? 'Nên sao lưu vùng khởi động trước khi ghi.' : 'Đã khóa ghi. Kiểm tra dung lượng, phân vùng đang gắn và môi trường cứu hộ.'
    controls(safe,active)
  } catch {
    $('connection').textContent='Không nhận được trạng thái · Đang thử lại…'
    controls(false,false)
  } finally { polling=false }
}
for (const button of document.querySelectorAll('[data-view]')) {
  button.onclick=async()=>{
    const pane=$('detail')
    if (!pane.hidden && pane.dataset.view===button.dataset.view) { pane.hidden=true; return }
    pane.dataset.view=button.dataset.view; pane.hidden=false; pane.textContent='Đang tải…'
    let text
    try { text=await api(button.dataset.view) } catch(e) { text=e.message }
    if (pane.dataset.view===button.dataset.view) pane.textContent=text || 'Chưa có dữ liệu.'
  }
}
$('backup').onclick=()=>location.assign('/cgi-bin/api?backup')
for (const [action,question] of [['cancel','Hủy phiên ghi? Dữ liệu đã ghi sẽ không được hoàn tác.'],['reboot','Khởi động lại OC200 ngay?']]) {
  $(action).onclick=async()=>{
    if (!window.confirm(question)) return
    try { $('result').textContent=await api(action,{'X-Confirm':action.toUpperCase()}) }
    catch(e) { $('result').textContent=e.message }
    refresh()
  }
}
$('mode').onchange=()=>{
  const full=$('mode').value==='image'
  $('tree').hidden=$('dtb').disabled=full
  $('kind').textContent=full?'Ảnh eMMC (.img)':'Image ARM64'
  $('phrase').textContent=full?'ERASE EMMC':'WRITE BOOT'
  $('warning').textContent=(full?'Toàn bộ dữ liệu người dùng trên eMMC sẽ bị xóa.':'Image và DTB hiện tại sẽ bị ghi đè.')+' Giữ nguyên nguồn và kết nối cho đến khi đọc lại thành công.'
  $('confirm').value=$('payload').value=$('dtb').value=''
}
function progress(text,fraction) {
  $('progress').hidden=false
  if (fraction===undefined) $('progress').removeAttribute('value')
  else $('progress').value=fraction
  $('result').textContent=text
}
function checkFile(file,part,meta) {
  if (!Number.isSafeInteger(meta?.bytes) || !meta.bytes || file.size!==meta.bytes || !/^[a-f0-9]{64}$/.test(meta.sha256)) {
    throw Error(`Kiểm tra manifest, kích thước và định dạng chưa nén của ${part}.`)
  }
  return new Promise((resolve,reject)=>{
    const worker=new Worker('hash.js')
    progress(`Kiểm tra ${part}…`,0)
    worker.onerror=()=>{ worker.terminate(); reject(Error('Không thể chạy SHA-256.')) }
    worker.onmessage=({data})=>{
      if (data.bytes) { progress(`Kiểm tra ${part} · ${bytes(data.bytes)} / ${bytes(file.size)}`,data.bytes/file.size); return }
      worker.terminate()
      if (data.error || data.digest!==meta.sha256) reject(Error(`Không đọc được ${part} hoặc SHA-256 không khớp.`))
      else resolve({file,part,chunks:data.chunks,headers:{'X-Part':part,'X-SHA256':data.digest}})
    }
    worker.postMessage({file,step})
  })
}
$('flash').onsubmit=async event=>{
  event.preventDefault()
  if (busy || $('inputs').disabled) return
  const phrase=$('confirm').value
  if (phrase!==$('phrase').textContent) { $('result').textContent='Cụm từ xác nhận chưa đúng.'; return }
  busy=true; controls(false,false)
  let started=false
  try {
    const manifest=$('manifest').files[0], part=$('mode').value
    if (manifest.size>1048576) throw Error('Manifest quá lớn.')
    const m=JSON.parse(await manifest.text())
    if (m.sector_bytes!==512 || m.image?.bytes!==3907452928 || m.components?.kernel?.start_lba!==1024 || m.components?.dtb?.start_lba!==896) {
      throw Error('Cần build-manifest.json của OC200.')
    }
    const files=[await checkFile($('payload').files[0],part,part==='image'?m.image:m.components.kernel)]
    const headers={...files[0].headers,'X-Size':files[0].file.size,'X-Confirm':phrase}
    if (part==='kernel') {
      files.push(await checkFile($('dtb').files[0],'dtb',m.components.dtb))
      headers['X-DTB-Size']=m.components.dtb.bytes
      headers['X-DTB-SHA256']=m.components.dtb.sha256
    }
    await api('begin',headers); started=true
    for (const {file,part,chunks,headers} of files) {
      for (let i=0;i<file.size;i+=step) {
        progress(`Đang ghi ${part} · ${bytes(i)} / ${bytes(file.size)}`,i/file.size)
        await api('chunk',{...headers,'X-Offset':i,'X-Chunk-SHA256':chunks[i/step]},file.slice(i,i+step))
      }
      progress(`Đang đọc lại ${part} để đối chiếu SHA-256. Có thể mất vài phút…`)
      await api('finish',headers)
    }
    progress('Ghi thành công. SHA-256 đọc lại khớp với manifest.',1)
  } catch(e) {
    $('progress').hidden=true
    $('result').textContent=(started?'Ghi chưa hoàn tất. Không khởi động lại. ':'')+(e instanceof SyntaxError?'Manifest không phải JSON hợp lệ.':e.message)
  } finally {
    $('confirm').value=''; busy=false; refresh()
  }
}
window.onbeforeunload=e=>{ if (busy) { e.preventDefault(); e.returnValue='' } }
$('mode').onchange()
refresh(); setInterval(refresh,5000)
