// Adaptateur des SDK ONNX et WebRTC. Phoenix décide des transitions de parole.
import {spawn, spawnSync} from 'node:child_process';
import {once} from 'node:events';
import {createInterface} from 'node:readline';
import {existsSync, mkdtempSync, rmSync} from 'node:fs';
import {fileURLToPath} from 'node:url';
import {silero, wakeWord} from './models.mjs';

const env = process.env;
const mode = process.argv[2];
const rate = 16000;
const pcm = ['-ar','16000','-ac','1','-f','s16le'];
const quiet = ['-nostdin','-loglevel','error'];
const filter = ['-af','highpass=f='+env.PHX_HZ+':p=2'];
const fileArgs = path => [...quiet,'-i',path,...pcm,'pipe:1'];
const samples = b => new Int16Array(b.buffer,b.byteOffset,b.length/2);

async function* blocks(stream, size, pad=false) {
  let pending = Buffer.alloc(0);
  for await (const chunk of stream) {
    pending = Buffer.concat([pending,chunk]);
    while (pending.length >= size) {
      yield pending.subarray(0,size);
      pending = pending.subarray(size);
    }
  }
  if (pad && pending.length) yield Buffer.concat([pending],size);
}

async function* decode(args, input) {
  const child = spawn('ffmpeg',args,{stdio:[input?'pipe':'ignore','pipe','inherit']});
  const done = once(child,'close');
  if (input) {
    input.on("error", err => child.stdin.destroy(err));
    child.stdin.on("error", err => child.stdout.destroy(err));
    input.pipe(child.stdin);
  }
  try {
    yield* child.stdout;
    const [code] = await done;
    if (code !== 0) throw Error('Décodage audio impossible');
  } finally { child.kill(); }
}

async function scoreFile() {
  const size = mode === 'vad' ? 512 : 1280;
  const predict = await (mode === 'vad' ? silero() : wakeWord());
  let offset = 0;
  for await (const b of blocks(decode(fileArgs(env.PHX_INPUT)),size*2,true)) {
    const score = await predict(samples(b));
    console.log((offset/rate).toFixed(3),score.toFixed(4));
    offset += size;
  }
}

async function transport() {
  if (mode === 'local') {
    const mic = spawn('arecord',['-q','-r','16000','-c','1','-f','S16_LE','-t','raw'],
                      {stdio:['ignore','pipe','inherit']});
    mic.on('error',e => mic.stdout.destroy(e));
    mic.on('exit',code => { if (code) mic.stdout.destroy(Error('arecord: '+code)); });
    return {
      input:mic.stdout,
      async play(path,signal) {
        const player = spawn('aplay',['-q',path],{stdio:'inherit',signal});
        if ((await once(player,'close'))[0] !== 0) throw Error('aplay');
      },
      clear() {},
      async close() { mic.kill(); }
    };
  }
  if (!env.PHX_PARTICIPANT || !env.LIVEKIT_URL || !env.LIVEKIT_TOKEN)
    throw Error('PHX_PARTICIPANT, LIVEKIT_URL et LIVEKIT_TOKEN requis');
  const rtc = await import('@livekit/rtc-node');
  const {Readable} = await import('node:stream');
  const room = new rtc.Room();
  const remote = new Promise(resolve => {
    room.on('trackSubscribed',(track,_,peer) => {
      if (peer.identity === env.PHX_PARTICIPANT && track.kind === rtc.TrackKind.KIND_AUDIO)
        resolve(track);
    });
    room.on('disconnected',() => resolve(null));
  });
  await room.connect(env.LIVEKIT_URL,env.LIVEKIT_TOKEN);
  const source = new rtc.AudioSource(rate,1,80);
  const track = rtc.LocalAudioTrack.createAudioTrack('phoenix',source);
  await room.localParticipant.publishTrack(track,new rtc.TrackPublishOptions());
  async function* receive() {
    const subscribed = await remote;
    if (!subscribed) return;
    for await (const frame of new rtc.AudioStream(subscribed,rate,1))
      yield Buffer.from(frame.data.buffer,frame.data.byteOffset,frame.data.byteLength);
  }
  return {
    input:Readable.from(receive()),
    async play(path,signal) {
      for await (const b of blocks(decode(fileArgs(path)),640,true)) {
        if (signal.aborted) return;
        await source.captureFrame(new rtc.AudioFrame(samples(b),rate,1,320));
      }
      await source.waitForPlayout();
    },
    clear() { source.clearQueue(); },
    async close() { await track.close(); await source.close(); await room.disconnect(); await rtc.dispose(); }
  };
}

async function respond(data,io,signal) {
  const dir = mkdtempSync(env.PHX_TMP+'/turn-');
  const input = dir+'/in.wav', output = dir+'/out.wav';
  try {
    const encode = spawnSync('ffmpeg',[...quiet,...pcm,'-i','pipe:0',input],{input:data});
    if (encode.status !== 0) throw Error('Encodage WAV');
    const child = spawn(env.PHX_VOICE_BIN,['reply'],{detached:true,stdio:'inherit',
      env:{...env,PHX_INPUT:input,PHX_OUTPUT:output}});
    const interrupt = () => {
      if (child.pid && child.exitCode === null) {
        try { process.kill(-child.pid,'SIGTERM'); } catch (e) { if (e.code !== 'ESRCH') throw e; }
      }
    };
    signal.addEventListener('abort',interrupt,{once:true});
    const [code] = await once(child,'close');
    signal.removeEventListener('abort',interrupt);
    if (signal.aborted) return;
    if (code !== 0) throw Error('Échec du traitement Phoenix');
    if (existsSync(output)) await io.play(output,signal);
  } finally { rmSync(dir,{recursive:true,force:true}); }
}

async function duplex() {
  const vad = await silero(), wake = await wakeWord();
  const io = await transport();
  const control = spawn(fileURLToPath(new URL('./voice-run',import.meta.url)),['control'],
                        {stdio:['pipe','pipe','inherit']});
  const decisions = createInterface({input:control.stdout})[Symbol.asyncIterator]();
  let active, pending = Buffer.alloc(0), pre = [], frames = [], listening = false;
  function cancel() {
    active?.abort();
    active = undefined;
    io.clear();
  }
  const stop = () => { cancel(); io.input.push(null); };
  process.once('SIGINT',stop);
  process.once('SIGTERM',stop);
  try {
    const filtered = decode([...quiet,'-probesize','32','-analyzeduration','0',...pcm,'-i','pipe:0',...filter,...pcm,'-flush_packets','1','pipe:1'],io.input);
    for await (const b of blocks(filtered,1024)) {
      let event = 'Q';
      if (!listening && !active) {
        pending = Buffer.concat([pending,b]);
        if (pending.length >= 2560) {
          if (await wake(samples(pending.subarray(0,2560))) >= 0.5) event = 'W';
          pending = pending.subarray(2560);
        }
      } else {
        const speech = await vad(samples(b)) >= 0.5;
        event = active ? (speech?'B':'I') : (speech?'S':'Q');
      }
      control.stdin.write(event);
      let action = (await decisions.next()).value;
      if (action?.startsWith('[VM]')) action = (await decisions.next()).value;
      pre.push(b);
      if (pre.length > 8) pre.shift();
      listening = true;
      switch (action) {
        case 'sleep': listening = false; pre = []; break;
        case 'listen': pending = Buffer.alloc(0); break;
        case 'interrupt': cancel(); frames = pre.slice(); break;
        case 'record': frames.push(b); break;
        case 'reply': {
          frames.push(b);
          const request = active = new AbortController();
          respond(Buffer.concat(frames),io,request.signal)
            .catch(e => { if (!request.signal.aborted) console.error(e); })
            .finally(() => { if (active === request) active = undefined; });
          frames = []; pre = []; listening = false;
          break;
        }
        default: throw Error('Contrôleur Phoenix interrompu');
      }
    }
  } finally {
    cancel();
    control.stdin.end();
    await io.close();
  }
}

if (mode === 'wake' || mode === 'vad') await scoreFile();
else if (mode === 'test') {
  const rtc = await import('@livekit/rtc-node');
  const source = new rtc.AudioSource(rate,1,80);
  await source.captureFrame(new rtc.AudioFrame(new Int16Array(320),rate,1,320));
  source.clearQueue();
  await source.close();
  await rtc.dispose();
} else await duplex();
