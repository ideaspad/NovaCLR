// Minimal standalone Wasm experiment. All functions are Wasm, no IL interpreter.
import assert from 'node:assert/strict';

// This tiny module uses only single-byte lengths and positive small constants.
function length(n) {
    assert(n >= 0 && n < 128);
    return n;
}
const vector = data => [length(data.length), ...data];
const section = (id, data) => [id, ...vector(data)];
const expose = (name, kind, index) => [...vector([...Buffer.from(name)]), kind, index];
const body = (...instructions) => vector([0, ...instructions, 0x0b]);
const arg = [0x20, 0];
const constant = n => [0x41, n];
const damage = multiplier => body(...arg, ...constant(multiplier), 0x6c, 0x10, 5);
const addOne = [...constant(1), 0x6a];
const bytes = Uint8Array.from([
    0, 97, 115, 109, 1, 0, 0, 0,
    ...section(1, [2, 0x60, 1, 0x7f, 1, 0x7f, 0x60, 0, 1, 0x7f]),
    ...section(3, [6, 0, 0, 1, 0, 0, 0]),
    ...section(4, [1, 0x70, 0, 1]), // funcref table, one slot
    ...section(7, [6, ...expose('slots', 1, 0), ...expose('base', 0, 0),
        ...expose('changed', 0, 1), ...expose('wrong', 0, 2),
        ...expose('tick', 0, 3), ...expose('direct', 0, 4)]),
    ...section(10, [6, ...damage(2), ...damage(3), ...body(...constant(0)),
        ...body(...arg, ...constant(0), 0x11, 0, 0, ...addOne), // call_indirect type 0
        ...body(...arg, 0x10, 0, ...addOne), // call original directly
        ...body(...arg, ...constant(3), 0x6b)]) // Armor
]);
assert(WebAssembly.validate(bytes));
const {instance} = await WebAssembly.instantiate(bytes);
const {slots, base, changed, wrong, tick, direct} = instance.exports;
console.log(process.version);
for (const [target, k] of [[base, 2], [changed, 3], [base, 2]]) {
    slots.set(0, target);
    for (let p = -500; p <= 500; p++) {
        assert.equal(tick(p), k * p - 2);
        assert.equal(direct(p), 2 * p - 2);
    }
    console.log('indirect', tick(10), 'direct', direct(10));
}
slots.set(0, wrong); // funcref accepts a function with a different call signature.
assert.throws(() => tick(10), WebAssembly.RuntimeError);
slots.set(0, base);
assert.equal(tick(10), 18);
console.log('PASS: signature mismatch trapped on call, original restored');
