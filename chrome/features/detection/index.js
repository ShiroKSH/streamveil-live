export function detector(onMessage, onError) {
  const thread = new Worker(new URL("./model/worker.js", import.meta.url), {type: "module"});
  thread.onmessage = event => {
    if (event.data.error) onError(event.data.error);
    else onMessage(event.data);
  };
  thread.onerror = () => onError("Не удалось запустить обработку. Проверьте комплектность расширения.");
  return {
    send(bitmap, config, epoch, sampleTime) {
      thread.postMessage({bitmap, config, epoch, sampleTime}, [bitmap]);
    },
    close() { thread.terminate(); }
  };
}
