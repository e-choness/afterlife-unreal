// Turns NVIDIA WaveWorks' local waves shaders (Source/ThirdParty/WaveWorks/Shaders, MIT) into Unreal shader files in
// Shaders/WaveWorks. Unreal binds parameters by name and compiles for every platform itself, so the constant buffers
// become loose parameters, the registers go, and main becomes MainCS. Two changes for the pools:
// - the FFT size of a shader is a permutation (MAX_FFT_RESOLUTION), so a 1024 grid runs 512 threads a row, not 1024;
// - the overflow gutters along a pool's walls take the waves that reach them (AlPool, in texels of the grid).
// Run: node tools/convert/waveworks.js
const fs = require('fs');
const path = require('path');

const root = path.resolve(__dirname, '../..');
const from = path.join(root, 'Source/ThirdParty/WaveWorks/Shaders');
const to = path.join(root, 'Shaders/WaveWorks');
fs.mkdirSync(to, { recursive: true });

const named = (file) => file.endsWith('.cs.hlsl') ? file.replace('.cs.hlsl', '.usf') : file.replace('.hlsl', '.ush');

function convert(file, text) {
	text = text.replace(/\r\n/g, '\n');
	// cbuffer NAME : register(b0) { FIELDS } -> FIELDS, as loose parameters
	text = text.replace(/cbuffer\s+\w+\s*:\s*register\s*\(\s*b\d+\s*\)\s*\{([^}]*)\}\s*;?/g, (_, body) => body.trim() + '\n');
	text = text.replace(/\s*:\s*register\s*\(\s*[tusb]\d+\s*\)/g, '');
	text = text.replace(/#include\s+"([^"]+)\.hlsl"/g, (_, name) => `#include "/Afterlight/WaveWorks/${named(name + '.hlsl')}"`);
	text = text.replace(/#define MAX_FFT_RESOLUTION (\w+)/, '#ifndef MAX_FFT_RESOLUTION\n#define MAX_FFT_RESOLUTION $1\n#endif');
	text = text.replace(/\bvoid main\s*\(/, 'void MainCS(');

	if (file === 'LocalWaves_ReverseFFTStep2ColumnsAndWriteDisplacements.cs.hlsl') {
		const edge = text.indexOf('float BorderDamping(uint i, uint j)');
		if (edge < 0) throw new Error('BorderDamping not found');
		text = text.slice(0, edge) + text.slice(edge).replace('float BorderDamping(uint i, uint j)', 'float DomainBorderDamping(uint i, uint j)');
		const end = text.indexOf('\n}\n', text.indexOf('float DomainBorderDamping')) + 3;
		text = text.slice(0, end) + `
// Afterlight: the overflow gutters along the walls of a pool take the waves that reach them, within a few centimetres.
// AlPool is the water's rectangle in texels of the grid (x0, y0, x1, y1), x along the displacement texture's x (j here).
float4 AlPool;

float BorderDamping(uint i, uint j)
{
	float2 texel = float2(j, i);
	float2 beyond = max(AlPool.xy - texel, texel - AlPool.zw);
	float out_ = saturate(max(beyond.x, beyond.y) / 3.0);
	return DomainBorderDamping(i, j) * exp(-out_ * g_dT * 40.0);
}
` + text.slice(end);
	}

	const licence = text.match(/^\/\*[\s\S]*?\*\/\n/);
	const head = `// Converted by tools/convert/waveworks.js from Source/ThirdParty/WaveWorks/Shaders/${file} (NVIDIA WaveWorks 2.2, MIT).\n`;
	const platform = file.endsWith('.cs.hlsl') ? '#include "/Engine/Public/Platform.ush"\n' : '';
	return licence ? licence[0] + head + platform + text.slice(licence[0].length) : head + platform + text;
}

let count = 0;
for (const file of fs.readdirSync(from).filter((f) => f.endsWith('.hlsl')).sort()) {
	fs.writeFileSync(path.join(to, named(file)), convert(file, fs.readFileSync(path.join(from, file), 'utf8')));
	count++;
}
console.log(`${count} shaders in ${path.relative(root, to)}`);
