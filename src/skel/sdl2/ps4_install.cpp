#if defined(__PS4__) || defined(PS4_INSTALL_HOST_TEST)

#include "ps4_install.h"

#include <libunshield.h>

#include <dirent.h>
#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>

#include <algorithm>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace ps4 {

namespace {

constexpr uint32_t kSector = 2048;

// ---- ISO 9660 (2048-byte sectors), Joliet names when the disc has them -----------------------------------------------

struct IsoEntry
{
	std::string name; // as on the disc (Joliet: the long, mixed-case name; ";1" dropped)
	uint32_t lba = 0;
	uint32_t size = 0;
	bool dir = false;
};

struct Iso
{
	FILE *file = nullptr;
	std::map<std::string, IsoEntry> entries; // key: the lower-case path, "/" separated, no leading slash

	~Iso() { if(file) fclose(file); }

	bool read(uint64_t offset, void *dst, size_t n)
	{
		return fseeko(file, (off_t)offset, SEEK_SET) == 0 && fread(dst, 1, n, file) == n;
	}

	static uint32_t le32(const uint8_t *p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }

	static std::string lower(std::string s)
	{
		for(char &c : s)
			c = (char)tolower((unsigned char)c);
		return s;
	}

	std::string recordName(const uint8_t *rec, bool joliet)
	{
		const uint8_t len = rec[32];
		const uint8_t *n = rec + 33;
		std::string out;
		if(joliet)
			for(int i = 0; i + 1 < len; i += 2){
				const unsigned c = n[i] << 8 | n[i + 1];
				out += c < 0x80 ? (char)c : '_';
			}
		else
			out.assign((const char*)n, len);
		const size_t semi = out.find(';');
		if(semi != std::string::npos)
			out.resize(semi);
		if(!out.empty() && out.back() == '.')
			out.pop_back();
		return out;
	}

	bool readDir(uint32_t lba, uint32_t size, const std::string &prefix, bool joliet, int depth)
	{
		if(depth > 16)
			return false;
		std::vector<uint8_t> data((size + kSector - 1) / kSector * kSector);
		if(!read((uint64_t)lba * kSector, data.data(), data.size()))
			return false;
		for(size_t at = 0; at < size;){
			const uint8_t len = data[at];
			if(len == 0){ // records don't cross sectors: on to the next one
				at = (at / kSector + 1) * kSector;
				continue;
			}
			const uint8_t *rec = &data[at];
			at += len;
			if(rec[32] == 1 && (rec[33] == 0 || rec[33] == 1)) // "." and ".."
				continue;
			IsoEntry e;
			e.name = recordName(rec, joliet);
			e.lba = le32(rec + 2);
			e.size = le32(rec + 10);
			e.dir = (rec[25] & 2) != 0;
			const std::string path = prefix + e.name;
			entries[lower(path)] = e;
			if(e.dir && !readDir(e.lba, e.size, path + "/", joliet, depth + 1))
				return false;
		}
		return true;
	}

	bool open(const std::string &path)
	{
		file = fopen(path.c_str(), "rb");
		if(file == nullptr)
			return false;
		uint8_t vd[kSector];
		const uint8_t *root = nullptr;
		bool joliet = false;
		uint8_t primary[34], supplementary[34];
		bool havePrimary = false;
		for(uint32_t s = 16; s < 64 && read((uint64_t)s * kSector, vd, kSector); s++){
			if(memcmp(vd + 1, "CD001", 5) != 0 || vd[0] == 255)
				break;
			if(vd[0] == 1){
				memcpy(primary, vd + 156, 34);
				havePrimary = true;
			}
			if(vd[0] == 2 && vd[88] == '%' && vd[89] == '/' && (vd[90] == '@' || vd[90] == 'C' || vd[90] == 'E')){
				memcpy(supplementary, vd + 156, 34);
				joliet = true;
			}
		}
		if(joliet)
			root = supplementary;
		else if(havePrimary)
			root = primary;
		return root && readDir(le32(root + 2), le32(root + 10), "", joliet, 0);
	}

	const IsoEntry *find(const std::string &path) const
	{
		auto it = entries.find(lower(path));
		return it == entries.end() ? nullptr : &it->second;
	}
};

// ---- unshield's file access: "iso:/..." inside disc 1, everything else the console's files ------------------------------

const char *kIsoPrefix = "iso:";

struct Handle
{
	bool iso = false;
	FILE *real = nullptr;
	const IsoEntry *entry = nullptr;
	uint64_t pos = 0;
};

struct IsoDir
{
	std::vector<std::string> names;
	size_t next = 0;
	struct dirent ent;
};

Iso *gDisc1 = nullptr;

void *cbOpen(const char *name, const char *mode, void *)
{
	auto *h = new Handle;
	if(strncmp(name, kIsoPrefix, strlen(kIsoPrefix)) == 0){
		const char *rel = name + strlen(kIsoPrefix);
		while(*rel == '/')
			rel++;
		h->entry = gDisc1->find(rel);
		if(h->entry == nullptr || h->entry->dir || strchr(mode, 'w')){
			delete h;
			return nullptr;
		}
		h->iso = true;
		return h;
	}
	h->real = fopen(name, mode);
	if(h->real == nullptr){
		delete h;
		return nullptr;
	}
	return h;
}

int cbSeek(void *f, long int offset, int whence, void *)
{
	auto *h = (Handle*)f;
	if(!h->iso)
		return fseek(h->real, offset, whence);
	int64_t to = whence == SEEK_SET ? offset : whence == SEEK_CUR ? (int64_t)h->pos + offset : (int64_t)h->entry->size + offset;
	if(to < 0)
		return -1;
	h->pos = (uint64_t)to;
	return 0;
}

long int cbTell(void *f, void *)
{
	auto *h = (Handle*)f;
	return h->iso ? (long int)h->pos : ftell(h->real);
}

size_t cbRead(void *ptr, size_t size, size_t n, void *f, void *)
{
	auto *h = (Handle*)f;
	if(!h->iso)
		return fread(ptr, size, n, h->real);
	if(size == 0 || h->pos >= h->entry->size)
		return 0;
	const uint64_t want = std::min<uint64_t>((uint64_t)size * n, h->entry->size - h->pos);
	const uint64_t whole = want / size * size;
	if(whole == 0 || !gDisc1->read((uint64_t)h->entry->lba * kSector + h->pos, ptr, whole))
		return 0;
	h->pos += whole;
	return whole / size;
}

size_t cbWrite(const void *ptr, size_t size, size_t n, void *f, void *)
{
	auto *h = (Handle*)f;
	return h->iso ? 0 : fwrite(ptr, size, n, h->real);
}

int cbClose(void *f, void *)
{
	auto *h = (Handle*)f;
	int r = h->iso ? 0 : fclose(h->real);
	delete h;
	return r;
}

void *cbOpenDir(const char *name, void *)
{
	if(strncmp(name, kIsoPrefix, strlen(kIsoPrefix)) != 0)
		return opendir(name);
	auto *d = new IsoDir;
	for(const auto &kv : gDisc1->entries)
		if(kv.first.find('/') == std::string::npos)
			d->names.push_back(kv.second.name);
	return d;
}

// the real directories go through DIR*, the disc's through IsoDir: told apart by a set of the ones made here
std::vector<void*> gIsoDirs;

void *cbOpenDirTracked(const char *name, void *u)
{
	void *d = cbOpenDir(name, u);
	if(d && strncmp(name, kIsoPrefix, strlen(kIsoPrefix)) == 0)
		gIsoDirs.push_back(d);
	return d;
}

bool isIsoDir(void *d) { return std::find(gIsoDirs.begin(), gIsoDirs.end(), d) != gIsoDirs.end(); }

int cbCloseDir(void *d, void *)
{
	if(!isIsoDir(d))
		return closedir((DIR*)d);
	gIsoDirs.erase(std::find(gIsoDirs.begin(), gIsoDirs.end(), d));
	delete (IsoDir*)d;
	return 0;
}

struct dirent *cbReadDir(void *d, void *)
{
	if(!isIsoDir(d))
		return readdir((DIR*)d);
	auto *dir = (IsoDir*)d;
	if(dir->next >= dir->names.size())
		return nullptr;
	memset(&dir->ent, 0, sizeof(dir->ent));
	snprintf(dir->ent.d_name, sizeof(dir->ent.d_name), "%s", dir->names[dir->next++].c_str());
	return &dir->ent;
}

const UnshieldIoCallbacks kCallbacks = { cbOpen, cbSeek, cbTell, cbRead, cbWrite, cbClose, cbOpenDirTracked, cbCloseDir,
                                         cbReadDir };

// ---- the console's side ---------------------------------------------------------------------------------------------

void makeDirs(const std::string &path)
{
	for(size_t i = 1; i <= path.size(); i++)
		if(i == path.size() || path[i] == '/')
			mkdir(path.substr(0, i).c_str(), 0777); // FTP can reach what the game installs
}

bool exists(const std::string &path)
{
	struct stat st;
	return stat(path.c_str(), &st) == 0;
}

std::vector<std::string> isoFiles(const char *folder)
{
	std::vector<std::string> out;
	if(DIR *d = opendir(folder)){
		while(struct dirent *e = readdir(d)){
			std::string n = e->d_name;
			if(n.size() > 4 && strcasecmp(n.c_str() + n.size() - 4, ".iso") == 0)
				out.push_back(std::string(folder) + "/" + n);
		}
		closedir(d);
	}
	std::sort(out.begin(), out.end());
	return out;
}

std::string replaceBackslashes(std::string s)
{
	std::replace(s.begin(), s.end(), '\\', '/');
	return s;
}

} // namespace

bool
gameInstalled(const char *folder)
{
	const std::string f = folder;
	return exists(f + "/data/gta_vc.dat") && exists(f + "/models/gta3.img") && exists(f + "/Audio/FLASH.adf");
}

std::string
installFromDiscs(const char *folder, const std::vector<std::string> &imageFolders, InstallProgress progress)
{
	// which image is which
	std::unique_ptr<Iso> disc1, disc2;
	std::vector<std::string> images;
	for(const std::string &dir : imageFolders)
		for(const std::string &path : isoFiles(dir.c_str()))
			images.push_back(path);
	for(const std::string &path : images){
		std::unique_ptr<Iso> iso(new Iso);
		if(!iso->open(path))
			continue;
		if(!disc1 && iso->find("data1.hdr") && iso->find("data2.cab"))
			disc1 = std::move(iso);
		else if(!disc2 && iso->find("audio/flash.adf"))
			disc2 = std::move(iso);
	}
	if(!disc1 || !disc2)
		return std::string("Put both GTA Vice City PC disc images (.iso) in /data/GTAVC, /data/pkg or on a USB drive - ") +
		       (!disc1 && !disc2 ? "neither disc was found." : !disc1 ? "disc 1 is missing." : "disc 2 is missing.");

	// disc 1: the "App Executables" file group of its cabinets is the game folder
	gDisc1 = disc1.get();
	Unshield *u = unshield_open2((std::string(kIsoPrefix) + "/data1.hdr").c_str(), &kCallbacks, nullptr);
	if(u == nullptr){
		gDisc1 = nullptr;
		return "Disc 1's installer files can't be read (data1.hdr / data1.cab / data2.cab).";
	}
	UnshieldFileGroup *group = unshield_file_group_find(u, "App Executables");
	if(group == nullptr){
		unshield_close(u);
		gDisc1 = nullptr;
		return "Disc 1 is not the GTA Vice City PC disc this installer knows (no \"App Executables\" group).";
	}
	uint64_t total = 0, done = 0;
	for(unsigned i = group->first_file; i <= group->last_file; i++)
		if(unshield_file_is_valid(u, i))
			total += unshield_file_size(u, i);
	std::vector<const IsoEntry*> audio;
	for(const auto &kv : disc2->entries)
		if(kv.first.rfind("audio/", 0) == 0 && !kv.second.dir){
			audio.push_back(&kv.second);
			total += kv.second.size;
		}

	std::string error;
	for(unsigned i = group->first_file; i <= group->last_file && error.empty(); i++){
		if(!unshield_file_is_valid(u, i))
			continue;
		const char *dir = unshield_directory_name(u, unshield_file_directory(u, i));
		std::string dst = std::string(folder) + "/";
		if(dir && *dir)
			dst += replaceBackslashes(dir) + "/";
		makeDirs(dst.substr(0, dst.size() - 1));
		dst += unshield_file_name(u, i);
		if(progress)
			progress(unshield_file_name(u, i), total ? (float)done / total : 0.0f);
		if(!unshield_file_save(u, i, dst.c_str()))
			error = std::string("Couldn't write ") + dst + " (is there enough free space?)";
		done += unshield_file_size(u, i);
	}
	unshield_close(u);
	gDisc1 = nullptr;
	if(!error.empty())
		return error;

	// disc 2: Audio/ as it is
	const std::string audioDir = std::string(folder) + "/Audio";
	makeDirs(audioDir);
	std::vector<uint8_t> buf(1 << 20);
	for(const IsoEntry *e : audio){
		if(progress)
			progress(e->name.c_str(), total ? (float)done / total : 0.0f);
		const std::string dst = audioDir + "/" + e->name;
		FILE *out = fopen(dst.c_str(), "wb");
		if(out == nullptr)
			return std::string("Couldn't write ") + dst;
		for(uint32_t at = 0; at < e->size;){
			const uint32_t n = std::min<uint32_t>((uint32_t)buf.size(), e->size - at);
			if(!disc2->read((uint64_t)e->lba * kSector + at, buf.data(), n) || fwrite(buf.data(), 1, n, out) != n){
				fclose(out);
				return std::string("Couldn't copy ") + e->name + " from disc 2 (is there enough free space?)";
			}
			at += n;
		}
		fclose(out);
		done += e->size;
	}
	if(progress)
		progress("done", 1.0f);
	if(!gameInstalled(folder))
		return "The install finished but the game's files are still incomplete.";
	return "";
}

}

#endif
