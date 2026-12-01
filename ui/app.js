document.querySelectorAll('.nav button').forEach(btn => {
  btn.addEventListener('click', () => {
    document.querySelectorAll('.nav button').forEach(b => b.classList.remove('active'));
    btn.classList.add('active');
    document.querySelectorAll('.tab').forEach(t => t.classList.add('hidden'));
    document.getElementById(btn.dataset.tab).classList.remove('hidden');
  });
});

const API = 'http://127.0.0.1:8765';
let logTimer = null;
function pollLogs() {
  fetch(API + '/logs').then(r => r.json()).then(d => {
    document.getElementById('senderStatus').textContent = d.output || '(no output yet)';
  }).catch(() => {});
}
document.getElementById('startSender').addEventListener('click', () => {
  const q = new URLSearchParams({
    remote: document.getElementById('remote').value,
    port: document.getElementById('port').value,
    width: document.getElementById('width').value,
    height: document.getElementById('height').value,
    fps: document.getElementById('fps').value,
    bitrate: document.getElementById('bitrate').value,
    preset: document.getElementById('preset').value,
    mode: document.getElementById('mode').value
  });
  fetch(API + '/launch?' + q.toString()).then(r => r.json()).then(d => {
    if (d.error) { document.getElementById('senderStatus').textContent = 'Error: ' + d.error; return; }
    document.getElementById('senderStatus').textContent = 'Started PID ' + d.pid + '\n' + (d.binary || '');
    if (logTimer) clearInterval(logTimer);
    logTimer = setInterval(pollLogs, 1000);
  }).catch(e => {
    document.getElementById('senderStatus').textContent = 'Backend not reachable. Run: python ui/server.py\n' + e;
  });
});
