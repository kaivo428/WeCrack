// Optional design-time export. The Windows build uses the checked-in assets.
const fs = require('node:fs');
const path = require('node:path');
const { Resvg } = require('@resvg/resvg-js');
const assets = path.resolve(__dirname, '../assets');
const svg = fs.readFileSync(path.join(assets, 'wecrack.svg'), 'utf8');
const save = (file, bytes) => fs.writeFileSync(path.join(assets, file), bytes);
const render = (source, width) => new Resvg(source, { fitTo: { mode: 'width', value: width } }).render().asPng();

save('wecrack.png', render(svg, 1024));

// Each quadrant uses the same 100-unit coordinate system as the master.
// The final quadrant is the composite for the stationary and docking phases.
const parts = ['left', 'right', 'center'].map(id => {
    const group = svg.match(new RegExp('<g id="' + id + '"[^>]*>[\\s\\S]*?</g>'));
    if (!group) throw new Error('Missing logo component ' + id);
    return group[0].replace('id="' + id + '"', '');
});
const cells = [...parts, parts.join('')].map((part, i) =>
    '<g transform="translate(' + 100 * (i % 2) + ' ' + 100 * Math.floor(i / 2) + ')">' + part + '</g>');
const atlas = '<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 200 200">' +
    svg.match(/<defs>[\s\S]*?<\/defs>/)[0] + cells.join('') + '</svg>';
save('wecrack-folds.png', render(atlas, 1024));

// ICO with PNG-compressed images at common Windows shell sizes.
const sizes = [16, 20, 24, 32, 40, 48, 64, 96, 128, 256];
const directory = Buffer.alloc(6 + sizes.length * 16);
directory.writeUInt16LE(1, 2);
directory.writeUInt16LE(sizes.length, 4);
let offset = directory.length;
const frames = sizes.map((size, index) => {
    const png = render(svg, size);
    const p = 6 + index * 16;
    directory[p] = directory[p + 1] = size % 256;
    directory.writeUInt16LE(1, p + 4);
    directory.writeUInt16LE(32, p + 6);
    directory.writeUInt32LE(png.length, p + 8);
    directory.writeUInt32LE(offset, p + 12);
    offset += png.length;
    return png;
});
save('wecrack.ico', Buffer.concat([directory, ...frames]));
