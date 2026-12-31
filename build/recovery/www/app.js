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
    throw Error('Incomplete response. Check the logs before continuing.')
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
  return (n/1024**unit).toLocaleString('en',{maximumFractionDigits:2})+' '+['B','KiB','MiB','GiB'][unit]
}
function controls(active) {
  $('inputs').disabled = busy
  $('reset').disabled = $('write').disabled = busy || !!active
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
    const facts = [['Linux',value('kernel')],['Uptime',`${Math.floor(t/3600)} h ${Math.floor(t/60)%60} min`],
      ['Available RAM',bytes(value('MemAvailable')*1024)+' / '+bytes(value('MemTotal')*1024)],
      ['eMMC '+storage[1],bytes(storage[2]*512)]]
    $('facts').replaceChildren(...facts.map(([name,text])=>{
      const item=node('div',name); item.append(node('strong',text)); return item
    }))
    $('ports').replaceChildren()
    for (const [,name,state,speed,mac,rx,tx,rxErr,txErr] of rows.filter(r=>r[0]==='net')) {
      const row=node('div',''); row.className='port'
      const up=state==='up'
      if (['swp1','swp2'].includes(name)) $(name).classList.toggle('up',up)
      const link=node('span',up ? `● ${speed} Mb/s` : '○ Link down')
      if (up) link.className='up'
      const addresses=rows.filter(r=>r[0]==='addr' && r[1]===name).map(r=>r[2])
      const mode = name==='swp1' ? 'DHCP + SLAAC' : name==='swp2' ? 'Static IP' : ''
      if (name==='swp2' && !addresses.length) addresses.push('Waiting for 172.16.0.100/24 and fc00::100/64')
      row.append(node('b',name),link,node('span',[mode,...addresses].filter(Boolean).join(' · ')),
        node('span',`↓ ${bytes(rx)} ↑ ${bytes(tx)} · RX/TX errors: ${rxErr}/${txErr}`))
      row.title=mac; $('ports').append(row)
    }
    const active=value('active')
    $('connection').textContent='Connected · '+new Date().toLocaleTimeString('en')
    $('safety').textContent=active ? `Write in progress or incomplete: ${active}. Keep the device powered on.` :
      ''
    controls(active)
  } catch {
    $('connection').textContent='Status unavailable · Retrying…'
    controls(false)
  } finally { polling=false }
}
for (const button of document.querySelectorAll('[data-view]')) {
  button.onclick=async()=>{
    const pane=$('detail')
    if (!pane.hidden && pane.dataset.view===button.dataset.view) { pane.hidden=true; return }
    pane.dataset.view=button.dataset.view; pane.hidden=false; pane.textContent='Loading…'
    let text
    try { text=await api(button.dataset.view) } catch(e) { text=e.message }
    if (pane.dataset.view===button.dataset.view) pane.textContent=text || 'No data available.'
  }
}
let logText, readingLog=false, clearingLog=false, logVersion=0
function showLog(text) {
  if (text===logText) return
  logText=text
  const pane=$('install-log'), lines=text.split('\n')
  const follow=pane.scrollTop+pane.clientHeight>=pane.scrollHeight-4
  pane.replaceChildren(...lines.map((line,i)=>{
    const entry=node('span',text ? (i?'\n':'')+line : 'No installation entries yet.')
    entry.className=line.match(/^\[\d\d:\d\d:\d\d\] (INFO|SUCCESS|WARNING|ERROR) /)?.[1] || ''
    return entry
  }))
  if (follow) pane.scrollTop=pane.scrollHeight
  const last=lines[lines.length-1]
  $('metrics').textContent=last.match(/^\[\d\d:\d\d:\d\d\] INFO (.+\(\d+(?:\.\d+)?%\) \| .+ \| ETA .+)$/)?.[1] || ''
  $('copy-log').disabled=$('download-log').disabled=$('clear-log').disabled=!text
}
async function refreshLog() {
  if (readingLog || clearingLog) return
  readingLog=true
  const version=logVersion
  try {
    const text=await api('install-log')
    if (version!==logVersion) return
    showLog(text)
    $('log-error').textContent=''
  } catch {
    $('log-error').textContent='Log unavailable. Retrying…'
  } finally { readingLog=false }
}
$('clear-log').onclick=async()=>{
  clearingLog=true
  logVersion++
  $('clear-log').disabled=true
  $('log-action').textContent=''
  try {
    await api('clear-log',{})
    showLog('')
  } catch {
    $('clear-log').disabled=false
    $('log-action').textContent='Could not clear the log.'
  } finally { clearingLog=false }
}
$('copy-log').onclick=async()=>{
  try {
    if (navigator.clipboard) await navigator.clipboard.writeText(logText)
    else {
      // Recovery is typically served over plain HTTP.
      const selection=window.getSelection()
      selection.selectAllChildren($('install-log'))
      if (!document.execCommand('copy')) throw Error()
      selection.removeAllRanges()
    }
    $('log-action').textContent='Log copied.'
  } catch { $('log-action').textContent='Copy unavailable. Select the log and copy manually.' }
}
$('download-log').onclick=()=>{
  const link=document.createElement('a')
  link.href=URL.createObjectURL(new Blob([logText+'\n'],{type:'text/plain'}))
  link.download='oc200-install.log'
  link.click()
  setTimeout(()=>URL.revokeObjectURL(link.href),1000)
}
$('backup').onclick=()=>location.assign('/cgi-bin/api?backup')
for (const [action,question] of [['cancel','Cancel the write? Data already written cannot be restored automatically.'],['reboot','Reboot the OC200 now?']]) {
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
  $('kind').textContent=full?'eMMC image (.img or .img.zst)':'ARM64 kernel (Image or Image.zst)'
  $('warning').textContent=(full?'This will erase all user data on the eMMC.':'This will overwrite the current kernel Image and DTB.')+' Keep power and network connected until flashing finishes.'
  $('payload').value=$('dtb').value=''
}
function progress(text,fraction) {
  $('progress').hidden=false
  if (fraction===undefined) $('progress').removeAttribute('value')
  else $('progress').value=fraction
  $('result').textContent=text
}
$('reset').onclick=async()=>{
  if (busy || $('reset').disabled) return
  busy=true; controls(false)
  progress('Clearing overlay and work directories. Keep the device powered on.')
  try {
    await api('reset',{})
    progress('Factory reset complete.',1)
  } catch(e) {
    $('progress').hidden=true
    $('result').textContent='Factory reset failed. '+e.message
  } finally {
    busy=false; refresh()
  }
}
$('flash').onsubmit=async event=>{
  event.preventDefault()
  if (busy || $('write').disabled) return
  busy=true; controls(false)
  let started=false
  try {
    const part=$('mode').value, file=$('payload').files[0]
    const compressed=/\.zst$/i.test(file.name)
    const files=[{part,file,compressed}]
    const headers={'X-Part':part,'X-Size':file.size,'X-Filename':encodeURIComponent(file.name)}
    if (compressed) headers['X-Compression']='zstd'
    if (part==='kernel') {
      const dtb=$('dtb').files[0]
      const tree=new DataView(await dtb.slice(0,8).arrayBuffer())
      if (dtb.size<40 || dtb.size>12800 || tree.getUint32(0)!==0xd00dfeed || tree.getUint32(4)!==dtb.size)
        throw Error('Select an uncompressed OC200 DTB.')
      files.push({file:dtb,part:'dtb'})
      headers['X-DTB-Size']=dtb.size
      headers['X-DTB-Filename']=encodeURIComponent(dtb.name)
    }
    await api('begin',headers); started=true
    for (const {file,part,compressed} of files) {
      for (let i=0;i<file.size;i+=step) {
        progress(`${compressed?'Uploading':'Writing'} ${part} · ${bytes(i)} / ${bytes(file.size)}`,i/file.size)
        await api('chunk',{'X-Part':part,'X-Offset':i},file.slice(i,i+step))
      }
      if (compressed) progress(`Decompressing and flashing ${part} on the device. This may take several minutes. Keep power and network connected.`)
      await api('finish',{'X-Part':part})
    }
    progress('Flash complete.',1)
  } catch(e) {
    $('progress').hidden=true
    $('result').textContent=(started?'Write incomplete. Do not reboot. ':'')+e.message
  } finally {
    busy=false; refresh()
  }
}
window.onbeforeunload=e=>{ if (busy) { e.preventDefault(); e.returnValue='' } }
$('mode').onchange()
refresh(); setInterval(refresh,5000)
refreshLog(); setInterval(refreshLog,1000)
