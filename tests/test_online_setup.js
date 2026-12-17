const {readFileSync} = require('node:fs');
const {runInNewContext} = require('node:vm');
const assert = require('node:assert/strict');

const source = readFileSync('main/eva_setup.html','utf8').split('<script>')[1].split('</script>')[0];
const fields = { form:{}, '#ssid':{}, '#pw':{}, '#msg':{} };
let sent = 0;
const env = { TextEncoder, document:{querySelector:s=>fields[s]}, fetch:async(url, request)=>{
    sent++;
    assert.equal(url,'/connect');
    assert.equal(request.method,'POST');
    assert.equal(request.headers['Content-Type'],'application/json');
    assert.deepEqual(JSON.parse(request.body),{ssid:fields['#ssid'].value,password:fields['#pw'].value});
    return {ok:true};
}};
runInNewContext(source,env);
async function submit(ssid,password) {
    fields['#ssid'].value=ssid;
    fields['#pw'].value=password;
    await fields.form.onsubmit({preventDefault(){}});
    return fields['#msg'].textContent;
}
(async()=>{
    for (const args of [['',''],['界'.repeat(11),''],['test','short'],['test','界'.repeat(22)]])
        assert.match(await submit(...args),/检查/);
    assert.equal(sent,0);
    assert.match(await submit('开放网络',''),/已提交/);
    assert.match(await submit('中文+&"','t&%"1234'),/已提交/);
    assert.equal(sent,2);
    env.fetch=async()=>({ok:false});
    assert.match(await submit('test',''),/未提交/);
    env.fetch=async()=>{throw Error('offline')};
    assert.match(await submit('test',''),/中断/);
    console.log('online phone setup passed');
})().catch(error=>{console.error(error);process.exitCode=1});
