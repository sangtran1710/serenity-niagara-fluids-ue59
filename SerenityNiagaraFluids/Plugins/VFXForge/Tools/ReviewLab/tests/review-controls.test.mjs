import test from 'node:test';
import assert from 'node:assert/strict';
import { alignedTimes, linkVideos } from '../public/review-controls.mjs';

class Video extends EventTarget {
  duration = 3; currentTime = 0; paused = true; ended = false;
  async play() { this.paused = false; }
  pause() { if (!this.paused) { this.paused = true; this.dispatchEvent(new Event('pause')); } }
}
test('alignment clamps to common interval for positive/negative offsets', () => {
  assert.deepEqual(alignedTimes(0,-.5,3,3),{ref:.5,result:0,start:.5,end:3});
  assert.deepEqual(alignedTimes(3,.5,3,3),{ref:2.5,result:3,start:0,end:2.5});
  assert.equal(alignedTimes(0,5,3,3),null);
  assert.equal(alignedTimes(0,0,NaN,3),null);
});
test('paired play, pause, drift correction and end boundary', async () => {
  const ref=new Video(),result=new Video();const pair=linkVideos(ref,result,.5);
  await pair.play();assert.equal(result.currentTime,.5);assert.equal(result.paused,false);
  ref.currentTime=1;ref.dispatchEvent(new Event('timeupdate'));assert.equal(result.currentTime,1.5);
  pair.pause();assert.equal(ref.paused,true);assert.equal(result.paused,true);
  await pair.play();ref.currentTime=2.5;ref.dispatchEvent(new Event('timeupdate'));assert.equal(ref.paused,true);
  pair.dispose();
});
test('time stepping validates FPS, pauses both and respects negative offset', () => {
  const ref=new Video(),result=new Video();const pair=linkVideos(ref,result,-.5);
  pair.step(-1,24);assert.equal(ref.currentTime,.5);assert.equal(result.currentTime,0);
  pair.step(1,24);assert.ok(Math.abs(ref.currentTime-(.5+1/24))<1e-9);
  assert.throws(()=>pair.step(1,0),/Frames per second/);pair.dispose();
});
test('independent pause and disposal do not keep controlling other media', async () => {
  const ref=new Video(),result=new Video();const pair=linkVideos(ref,result,0);
  await ref.play();await result.play();ref.pause();assert.equal(result.paused,false);
  pair.dispose();await result.play();ref.currentTime=1;ref.dispatchEvent(new Event('timeupdate'));assert.equal(result.currentTime,0);
});
