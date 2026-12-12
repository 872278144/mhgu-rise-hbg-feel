// Offline tests of the same transform that is embedded in the tool.
import assert from "node:assert/strict";
import {readFileSync} from "node:fs";
import {runInNewContext, Script} from "node:vm";

const html = readFileSync(new URL("../PC-Controller.html", import.meta.url),"utf8");
const [transform,ui] = [...html.matchAll(/<script[^>]*>([\s\S]*?)<\/script>/g)].map(m=>m[1]);
const {convert} = runInNewContext(transform+"\n({convert})",{},{timeout:1000});
new Script(ui);
assert.doesNotMatch(transform+ui, /fetch\(|XMLHttpRequest|localStorage|WebSocket|innerHTML/);
assert.match(html,/default-src 'none'/);

const key = {r:"R",zl:"ZL",zr:"ZR",a:"A"};
const pad = {left_joycon:{button_zl:"ZL", button_l:"L"},
             right_joycon:{button_r:"R", button_zr:"ZR", button_a:"A", button_b:"B"},
             sensitivity:0.75, name:"测试手柄"};
const ini=['\ufeff[Controls]','; 测试手柄','button_b="engine:sdl,button:B"'];
for (const [k,v] of Object.entries(key)) {
    ini.push('button_'+k+'="button:'+v+',engine:sdl,port:0"');
    if (k!=="zl") ini.push('button_'+k+'\\default=true');
}
const original=ini.join("\r\n")+"\r\n";
for (const [type,shot,want] of [
    ["1",true, {zl:"R", r:"ZL", a:"ZR", zr:"A"}],
    ["1",false,{zl:"R", r:"ZL", a:"A",  zr:"ZR"}],
    ["2",true, {zl:"A", r:"R",  a:"ZR", zr:"ZL"}],
    ["2",false,{zl:"ZR",r:"R",  a:"A",  zr:"ZL"}],
]) {
    const json=convert(JSON.stringify(pad),"MyPad.json",type,shot);
    const result=JSON.parse(json.data);
    assert.equal(result.left_joycon.button_l,"L");
    assert.equal(result.right_joycon.button_b,"B");
    assert.equal(result.sensitivity,0.75);
    const ini=convert(original,"原手柄.ini",type,shot);
    assert(ini.data.startsWith("\ufeff[Controls]\r\n; 测试手柄"));
    assert(!/(?<!\r)\n/.test(ini.data));
    assert(ini.data.includes('button_b="engine:sdl,button:B"'));
    for (const [k,v] of Object.entries(want)) {
        const side = k==="zl" ? result.left_joycon : result.right_joycon;
        assert.equal(side["button_"+k],v);
        assert(ini.data.includes('button_'+k+'="button:'+v+',engine:sdl,port:0"'));
        if(v!==key[k]) assert(ini.data.includes('button_'+k+'\\default=false'));
    }
    assert.throws(()=>convert(ini.data,ini.name,type,shot));
    assert.throws(()=>convert(json.data,json.name,type,shot));
}
const named = {LeftJoycon:{ButtonZl:"LeftTrigger"},
               RightJoycon:{ButtonZr:"RightTrigger", ButtonR:"RightShoulder", ButtonA:"B"}};
const alt=JSON.parse(convert(JSON.stringify(named),"custom.json","1",true).data);
assert.equal(alt.RightJoycon.ButtonA,"RightTrigger");
assert.equal(alt.RightJoycon.ButtonR,"LeftTrigger");
for (const [name,src] of [
    ["qt-config.ini",original], ["input.ini",original+"[Settings]\n"],
    ["global.ini",original+"player_2_button_a=5\n"],
    ["bad.ini",original+'button_a="x"\n'], ["bad.ini",original.replace('button:ZL','button:R')],
    ["bad.ini",original.replace("button_a=","absent=")], ["bad.json","{"],
    ["big.ini","a".repeat(524289)], ["bad.txt",original], ["bad.ini","bad\0"],
    ["config.json",JSON.stringify(pad)], ["unbound.json",JSON.stringify(pad).replace('"ZR"','"Unbound"')],
    ["global.json",JSON.stringify({input_config:[pad]})], ["global.json","null"],
]) assert.throws(()=>convert(src,name,"1",true),name);
console.log("PASS INI + JSON, both control types, two mapping options, BOM/CRLF, malformed profiles");

// Exercise the UI logic offline. Check the actual Blob and manual text match,
// without depending on a browser's download permissions or on local profiles.
const parts = {};
let saved, filename, clicked=false;
function node() {
    return {addEventListener(event,handler){this[event]=handler;},replaceChildren(){},
            insertRow:node,insertCell:node,appendChild(x){return x;},remove(){},
            toggleAttribute(){},click(){clicked=true; filename=this.download;}};
}
for (const k of ["pad","scheme","shot","result","save","manual","copy","preview","note"]) parts[k]=node();
const document={getElementById:id=>parts[id],createElement:node,body:node()};
const url={createObjectURL(b){saved=b;return "blob:local";}, revokeObjectURL(){}};
parts.scheme.value="2"; parts.shot.checked=true;
runInNewContext(transform+"\n"+ui,{document,Blob,TextDecoder,URL:url,setTimeout:f=>f()},{timeout:1000});
for(const [name,text] of [["Base.ini",original],["MyPad.json",JSON.stringify(pad)]]) {
    const bytes=new TextEncoder().encode(text);
    parts.pad.files=[{name, size:bytes.length, async arrayBuffer(){return bytes.buffer;}}];
    await parts.pad.change();
    const expected=convert(text,name,"2",true);
    assert.equal(parts.save.disabled,false);
    assert.equal(parts.manual.hidden,false);
    assert.equal(parts.copy.value,expected.data);
    clicked=false;
    parts.save.click();
    assert(clicked && filename===expected.name);
    assert.deepEqual(Buffer.from(await saved.arrayBuffer()),Buffer.from(expected.data));
}
parts.pad.files=[];
await parts.pad.change();
assert(parts.save.disabled && parts.manual.hidden && parts.copy.value==="");
console.log("PASS browser event handlers, download Blob bytes and manual UTF-8 fallback");
