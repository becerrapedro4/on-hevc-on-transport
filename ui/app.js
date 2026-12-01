document.querySelectorAll('.nav button').forEach(btn => {
  btn.addEventListener('click', () => {
    document.querySelectorAll('.nav button').forEach(b => b.classList.remove('active'));
    btn.classList.add('active');
    document.querySelectorAll('.tab').forEach(t => t.classList.add('hidden'));
    document.getElementById(btn.dataset.tab).classList.remove('hidden');
  });
});

document.getElementById('startSender').addEventListener('click', () => {
  const params = {
    remote: document.getElementById('remote').value,
    port: document.getElementById('port').value,
    width: document.getElementById('width').value,
    height: document.getElementById('height').value,
    fps: document.getElementById('fps').value,
    bitrate: document.getElementById('bitrate').value,
    preset: document.getElementById('preset').value,
    mode: document.getElementById('mode').value
  };
  const cmd = `on_signalgen --remote ${params.remote} --port ${params.port} --width ${params.width} --height ${params.height} --fps ${params.fps} --bitrate ${params.bitrate} --preset ${params.preset} ${params.mode === 'static' ? '--static' : ''}`;
  document.getElementById('senderStatus').textContent = 'Command:\n' + cmd + '\n\nRun this in a terminal (UI backend not connected yet).';
});
