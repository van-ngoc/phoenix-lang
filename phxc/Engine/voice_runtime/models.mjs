import * as ort from 'onnxruntime-node';
const load = path => ort.InferenceSession.create(path, {intraOpNumThreads:1, interOpNumThreads:1});
const tensor = (data, dims) => new ort.Tensor('float32', data, dims);
const env = process.env;

export async function silero() {
  const net = await load(env.PHX_SILERO);
  let state = tensor(new Float32Array(256), [2,1,128]);
  const input = new Float32Array(576);
  const sr = new ort.Tensor('int64', BigInt64Array.of(16000n), []);
  return async pcm => {
    for (let i=0; i<512; i++) input[64+i] = pcm[i]/32768;
    const out = await net.run({input:tensor(input,[1,576]), sr, state});
    state = out.stateN;
    input.copyWithin(0,512);
    return out.output.data[0];
  };
}

async function infer(net, data, shape) {
  const out = await net.run({[net.inputNames[0]]:tensor(data,shape)});
  return out[net.outputNames[0]].data;
}

export async function wakeWord() {
  const mel = await load(env.PHX_MEL);
  const embed = await load(env.PHX_EMBED);
  const classifier = await load(env.PHX_WAKE);
  const audio = new Float32Array(1760);
  const spectrogram = new Float32Array(76*32).fill(1);
  const features = new Float32Array(16*96);
  let steps = 0;
  return async pcm => {
    audio.copyWithin(0,1280);
    audio.set(pcm,480);
    const bins = await infer(mel,audio,[1,1760]);
    spectrogram.copyWithin(0,bins.length);
    spectrogram.set(bins.map(x => x/10+2),spectrogram.length-bins.length);
    const vector = await infer(embed,spectrogram,[1,76,32,1]);
    features.copyWithin(0,96);
    features.set(vector,15*96);
    const scores = await infer(classifier,features,[1,16,96]);
    return ++steps < 5 ? 0 : Math.max(...scores);
  };
}
