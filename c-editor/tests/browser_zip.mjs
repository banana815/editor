import assert from 'node:assert/strict';

export function crc32(bytes){
    let value=0xffffffff;
    for(const byte of bytes){
        value^=byte;
        for(let bit=0;bit<8;bit++)value=(value>>>1)^((0-(value&1))&0xedb88320);
    }
    return (value^0xffffffff)>>>0;
}

// The editor's archive writer stores each resource verbatim with an inline CRC.
export function unzip(bytes){
    const archive=Buffer.from(bytes),entries=new Map();
    let offset=0;
    while(archive.readUInt32LE(offset)===0x04034b50){
        assert.equal(archive.readUInt16LE(offset+8),0,'stored ZIP entry');
        const length=archive.readUInt32LE(offset+18),nameLength=archive.readUInt16LE(offset+26);
        const nameStart=offset+30,extraLength=archive.readUInt16LE(offset+28);
        const name=archive.toString('utf8',nameStart,nameStart+nameLength);
        const start=nameStart+nameLength+extraLength,end=start+length;
        const body=archive.subarray(start,end);
        assert.equal(body.length,length);
        assert.equal(crc32(body),archive.readUInt32LE(offset+14),'CRC of '+name);
        assert.ok(!entries.has(name),'unique ZIP entry '+name);
        entries.set(name,body);
        offset=end;
    }
    assert.equal(archive.readUInt32LE(offset),0x02014b50,'ZIP central directory');
    return entries;
}
