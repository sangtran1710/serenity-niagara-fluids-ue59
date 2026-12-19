export function alignedTimes(reference, offset, refDuration, resultDuration) {
  const start = Math.max(0, -offset);
  const end = Math.min(refDuration, resultDuration - offset);
  if (![reference, offset, refDuration, resultDuration].every(Number.isFinite) || end < start) return null;
  const ref = Math.max(start, Math.min(end, reference));
  return { ref, result: ref + offset, start, end };
}

// Reference drives linked playback. Time steps use user-supplied FPS, not decoded frame indices.
export function linkVideos(ref, result, offset, onError = () => {}) {
  let disposed = false, playing = false;
  const pause = () => { playing = false; ref.pause(); result.pause(); };
  const seek = time => {
    const times = alignedTimes(time, offset, ref.duration, result.duration);
    if (!times) throw new Error('Both videos must finish loading duration and have overlapping time intervals.');
    ref.currentTime = times.ref; result.currentTime = times.result;
    return times;
  };
  const align = () => { pause(); return seek(ref.currentTime); };
  const play = async () => {
    align();
    const times = alignedTimes(ref.currentTime, offset, ref.duration, result.duration);
    if (times.end - times.ref < .01) seek(times.start);
    playing = true;
    try { await Promise.all([ref.play(), result.play()]); if (disposed || !playing) pause(); }
    catch (error) { pause(); if (!disposed) onError(error.message); }
  };
  const update = () => {
    if (!playing || disposed) return;
    const times = alignedTimes(ref.currentTime, offset, ref.duration, result.duration);
    if (!times || ref.currentTime >= times.end - .015 || result.ended) { pause(); return; }
    if (Math.abs(result.currentTime - times.result) > .08) result.currentTime = times.result;
  };
  const refSeek = () => { if (!disposed && playing) update(); };
  const stopLinked = () => { if (playing) pause(); };
  const listeners = [[ref,'timeupdate',update],[ref,'seeking',refSeek],[ref,'ended',stopLinked],[result,'ended',stopLinked],[ref,'pause',stopLinked],[result,'pause',stopLinked]];
  listeners.forEach(([video,event,handler]) => video.addEventListener(event,handler));
  return { play, pause, align, step(direction, fps) {
    if (!Number.isFinite(fps) || fps < 1 || fps > 240) throw new Error('Frames per second must be between 1 and 240.');
    pause(); return seek(ref.currentTime + direction / fps);
  }, dispose() { disposed = true; listeners.forEach(([video,event,handler]) => video.removeEventListener(event,handler)); pause(); } };
}
