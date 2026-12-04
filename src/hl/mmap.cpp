/*
 * Hikaruloader (formerly Valkyrie)
 * Copyright (C) 2026, Benjamin Maurin (njz3)
 *
 * Derived from src/vk/mmap.c, Copyright (C) 2011, Stefano Teso.
 *
 * Hikaruloader is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * Hikaruloader is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with Hikaruloader.  If not, see <http://www.gnu.org/licenses/>.
 */

#include "hl/mmap.h"
#include "hl/machine.h"
#include "hl/profile.h"

#ifdef _WIN32
#define NOMINMAX
#include <windows.h>
#endif

namespace hl {

static inline unsigned
get_size_flag_for_size (unsigned size)
{
	switch (size) {
	case 1:
		return HL_REGION_SIZE_8;
	case 2:
		return HL_REGION_SIZE_16;
	case 4:
		return HL_REGION_SIZE_32;
	case 8:
		return HL_REGION_SIZE_64;
	}
	return 0;
}

int
Mmap::add (uint32_t lo, uint32_t hi, uint32_t mask, uint32_t flags,
           Buffer *buf, Device *dev, const char *name)
{
	HL_ASSERT (flags & HL_REGION_RW);
	HL_ASSERT (flags & HL_REGION_SIZE_ALL);
	HL_ASSERT (hi > lo);
	HL_ASSERT (mask != 0);
	HL_ASSERT (buf != NULL || dev != NULL);
	HL_ASSERT (name != NULL);

	Region r { lo, hi, mask, flags, buf, dev, name, true, true };

	for (const Region &e : regions)
		if (e.lo <= hi && lo <= e.hi) {
			if (e.flags & HL_REGION_R)
				r.first_r = false;
			if (e.flags & HL_REGION_W)
				r.first_w = false;
		}
	/* The granules it is in: its own where they were empty and it
	 * holds them whole; several regions where it does not (one already
	 * holding a granule whole, found first, keeps it) */
	if (granule_r.empty ()) {
		granule_r.assign (NUM_GRANULES, GRANULE_NONE);
		granule_w.assign (NUM_GRANULES, GRANULE_NONE);
	}
	if (lo < (NUM_GRANULES << GRANULE_BITS)) {
		const uint32_t last = MIN2 (hi, (NUM_GRANULES << GRANULE_BITS) - 1) >> GRANULE_BITS;
		const int32_t k = (int32_t) regions.size ();

		for (uint32_t g = lo >> GRANULE_BITS; g <= last; g++) {
			const uint32_t g_lo = g << GRANULE_BITS, g_hi = g_lo + ((1u << GRANULE_BITS) - 1);
			const int32_t mine = lo <= g_lo && hi >= g_hi ? k : GRANULE_MIXED;

			if ((flags & HL_REGION_R) && granule_r[g] == GRANULE_NONE)
				granule_r[g] = mine;
			if ((flags & HL_REGION_W) && granule_w[g] == GRANULE_NONE)
				granule_w[g] = mine;
		}
	}
	regions.push_back (r);
	last_r = last_w = NULL;
	if (use_pages)
		set_page_table (true);
	if (fast_base)
		set_fastmem (true);
	return 0;
}

/* A page goes to the table when the region find () would give for its
 * every byte is one RAM or ROM, in the host's order, unlogged: the regions
 * taken in find ()'s order, a page any earlier one touches is theirs */
void
Mmap::build_pages (std::vector<uint8_t *> &pages, uint32_t flags, uint32_t log_flag)
{
	const uint32_t size = 1u << PAGE_BITS;
	std::vector<bool> taken (NUM_PAGES, false);

	pages.assign (NUM_PAGES, NULL);
	for (const Region &r : regions) {
		uint32_t first = r.lo >> PAGE_BITS, last, page;

		if (!(r.flags & flags) || first >= NUM_PAGES)
			continue;
		last = MIN2 (r.hi >> PAGE_BITS, NUM_PAGES - 1);
		for (page = first; page <= last; page++) {
			uint32_t lo = page << PAGE_BITS, offs = lo & r.mask;

			if (taken[page])
				continue;
			taken[page] = true;
			if (lo < r.lo || lo + (size - 1) > r.hi ||
			    !(r.flags & HL_REGION_DIRECT) || (r.flags & log_flag) ||
			    r.buf->byte_order () == Buffer::BE32 ||
			    (r.mask & (size - 1)) != size - 1 ||
			    offs + size > r.buf->size ())
				continue;
			pages[page] = (uint8_t *) r.buf->ptr (offs);
		}
	}
}

#ifdef _WIN32
/* Windows 10 1803's placeholders, looked up: a reservation views replace
 * piece by piece (VirtualAlloc2, MapViewOfFile3) */
typedef PVOID (WINAPI *VirtualAlloc2Fn) (HANDLE, PVOID, SIZE_T, ULONG, ULONG,
                                          MEM_EXTENDED_PARAMETER *, ULONG);
typedef PVOID (WINAPI *MapViewOfFile3Fn) (HANDLE, HANDLE, PVOID, ULONG64, SIZE_T,
                                          ULONG, ULONG, MEM_EXTENDED_PARAMETER *, ULONG);

static bool
placeholders (VirtualAlloc2Fn *alloc, MapViewOfFile3Fn *map)
{
	HMODULE kernelbase = GetModuleHandleW (L"kernelbase.dll");

	if (!kernelbase)
		return false;
	*alloc = (VirtualAlloc2Fn) (void *) GetProcAddress (kernelbase, "VirtualAlloc2");
	*map = (MapViewOfFile3Fn) (void *) GetProcAddress (kernelbase, "MapViewOfFile3");
	return *alloc && *map;
}

typedef BOOL (WINAPI *UnmapViewOfFile2Fn) (HANDLE, PVOID, ULONG);
#endif

uint8_t *
Mmap::traps () const
{
#ifdef _WIN32
	if (!trap_base && use_pages && !fast_base)
		build_traps ();
#endif
	return trap_base;
}

void
Mmap::free_traps () const
{
#ifdef _WIN32
	if (!trap_base)
		return;
	for (void *view : trap_views)
		UnmapViewOfFile (view);
	trap_views.clear ();
	for (uint8_t *at = trap_base, *end = trap_base + TRAP_SPACE; at < end;) {
		MEMORY_BASIC_INFORMATION info;

		if (!VirtualQuery (at, &info, sizeof (info)))
			break;
		if (info.State != MEM_FREE)
			VirtualFree (info.AllocationBase, 0, MEM_RELEASE);
		at = (uint8_t *) info.BaseAddress + info.RegionSize;
	}
	trap_base = NULL;
	memset (trap_shown, 0, sizeof (trap_shown));
	memset (trap_writable, 0, sizeof (trap_writable));
#endif
}

/* The views again: the reservation kept (the code written reads at its
 * base), one placeholder again first */
void
Mmap::build_traps () const
{
#ifdef _WIN32
	const uint32_t granule = 1u << GRANULE_BITS;
	HMODULE kernelbase = GetModuleHandleW (L"kernelbase.dll");
	UnmapViewOfFile2Fn unmap2 = kernelbase ?
	        (UnmapViewOfFile2Fn) (void *) GetProcAddress (kernelbase, "UnmapViewOfFile2") : NULL;
	VirtualAlloc2Fn alloc;
	MapViewOfFile3Fn map;
	struct Run {
		uint32_t lo, size;
		HANDLE	 section;
		uint64_t offset;
		bool	 writable;
	};
	std::vector<Run> runs;

	if (!placeholders (&alloc, &map) || !unmap2 || !use_pages || fast_base) {
		free_traps ();
		return;
	}
	if (trap_base) {
		for (void *view : trap_views)
			unmap2 (GetCurrentProcess (), view, MEM_PRESERVE_PLACEHOLDER);
		trap_views.clear ();
		if (!VirtualFree (trap_base, TRAP_SPACE, MEM_RELEASE | MEM_COALESCE_PLACEHOLDERS)) {
			free_traps ();
			return;
		}
	} else {
		/* Below 2 GB where it can (above the system's shared page at
		 * 7FFE0000): the access's displacement then, no register for
		 * the base (sh4-x64.cpp, "Traps"); one memory map alone */
		static bool low_taken = false;

		if (!low_taken)
			trap_base = (uint8_t *) alloc (NULL, (PVOID) (uintptr_t) TRAP_LOW, TRAP_SPACE,
			                               MEM_RESERVE | MEM_RESERVE_PLACEHOLDER, PAGE_NOACCESS, NULL, 0);
		if (trap_base)
			low_taken = true;
		else
			trap_base = (uint8_t *) alloc (NULL, NULL, TRAP_SPACE, MEM_RESERVE | MEM_RESERVE_PLACEHOLDER,
			                               PAGE_NOACCESS, NULL, 0);
		if (!trap_base)
			return;
		if (hl::Profile::enabled)
			HL_PRINT ("mmap: the traps at %p", (void *) trap_base);
	}
	memset (trap_shown, 0, sizeof (trap_shown));
	memset (trap_writable, 0, sizeof (trap_writable));

	/* Each granule whose pages the table reads from one region's section,
	 * one after the other; the runs of them, from a section's run of
	 * offsets */
	for (uint32_t g = 0; g < NUM_GRANULES; g++) {
		const uint32_t lo = g << GRANULE_BITS, hi = lo + (granule - 1);
		const Region *reader = NULL;
		bool same = true, writable = true;

		for (const Region &r : regions)
			if ((r.flags & HL_REGION_R) && r.lo <= hi && r.hi >= lo) {
				reader = &r;
				break;
			}
		if (!reader || !reader->buf || !reader->buf->shared_section () ||
		    reader->lo > lo || reader->hi < hi || (reader->mask & (granule - 1)) != granule - 1 ||
		    (lo & reader->mask) + granule > reader->buf->size ())
			continue;
		const uint32_t offs = lo & reader->mask;

		for (uint32_t p = 0; p < (granule >> PAGE_BITS) && same; p++) {
			const uint32_t page = (lo >> PAGE_BITS) + p;

			same = page < read_pages.size () &&
			       read_pages[page] == reader->buf->ptr (offs + (p << PAGE_BITS));
			/* Writable where the table writes it all in place
			 * (a code page's left to trap_page () below) */
			writable &= same && page < write_pages.size () && write_pages[page] == read_pages[page];
		}
		if (!same)
			continue;
		HANDLE section = (HANDLE) reader->buf->shared_section ();

		if (!runs.empty () && runs.back ().section == section && runs.back ().writable == writable &&
		    runs.back ().lo + runs.back ().size == lo && runs.back ().offset + runs.back ().size == offs)
			runs.back ().size += granule;
		else
			runs.push_back (Run { lo, granule, section, offs, writable });
		trap_shown[g >> 3] |= (uint8_t) (1u << (g & 7));
		if (writable)
			trap_writable[g >> 3] |= (uint8_t) (1u << (g & 7));
	}
	for (unsigned k = 0; k < WIDE_ALIASES; k++)
		for (const Run &r : runs) {
			uint8_t *at = trap_base + ((uint64_t) k << 29) + r.lo;
			void *view;

			VirtualFree (at, r.size, MEM_RELEASE | MEM_PRESERVE_PLACEHOLDER);
			view = map (r.section, GetCurrentProcess (), at, r.offset, r.size,
			            MEM_REPLACE_PLACEHOLDER, r.writable ? PAGE_READWRITE : PAGE_READONLY, NULL, 0);
			if (!view) {
				free_traps ();
				return;
			}
			trap_views.push_back (view);
		}
	/* The code pages now, read-only (the pages guarded were left out) */
	for (uint32_t page = 0; page < code_pages.size (); page++)
		if (code_pages[page])
			trap_page (page);
#endif
}

void
Mmap::trap_page (uint32_t page) const
{
#ifdef _WIN32
	const uint32_t g = page >> (GRANULE_BITS - PAGE_BITS);
	DWORD prot, old;

	if (!trap_base || g >= NUM_GRANULES || !((trap_shown[g >> 3] >> (g & 7)) & 1))
		return;
	if (page >= read_pages.size () || !read_pages[page])
		prot = PAGE_NOACCESS;
	else if (((trap_writable[g >> 3] >> (g & 7)) & 1) && page < write_pages.size () &&
	         write_pages[page] == read_pages[page] && !is_code_page (page))
		prot = PAGE_READWRITE;
	else
		prot = PAGE_READONLY;
	for (unsigned k = 0; k < WIDE_ALIASES; k++)
		VirtualProtect (trap_base + ((uint64_t) k << 29) + ((uint64_t) page << PAGE_BITS),
		                (SIZE_T) 1 << PAGE_BITS, prot, &old);
#else
	(void) page;
#endif
}

bool
Mmap::set_fastmem (bool on)
{
#ifdef _WIN32
	const SIZE_T granule = (SIZE_T) 1 << GRANULE_BITS;
	const SIZE_T space = (SIZE_T) NUM_GRANULES << GRANULE_BITS;
	VirtualAlloc2Fn alloc;
	MapViewOfFile3Fn map;
	uint32_t g;

	/* Off: the views go, the placeholders left freed one by one */
	if (fast_base) {
		uint8_t *at = fast_base, *end = fast_base + space;

		for (void *view : fast_views)
			UnmapViewOfFile (view);
		fast_views.clear ();
		while (at < end) {
			MEMORY_BASIC_INFORMATION info;

			if (!VirtualQuery (at, &info, sizeof (info)))
				break;
			if (info.State != MEM_FREE)
				VirtualFree (info.AllocationBase, 0, MEM_RELEASE);
			at = (uint8_t *) info.BaseAddress + info.RegionSize;
		}
		fast_base = NULL;
		memset (fast_read, 0, sizeof (fast_read));
		memset (fast_write, 0, sizeof (fast_write));
	}
	layout_version++;
	if (!on)
		return true;
	if (!placeholders (&alloc, &map))
		return false;
	free_traps ();

	fast_base = (uint8_t *) alloc (NULL, NULL, space,
	                               MEM_RESERVE | MEM_RESERVE_PLACEHOLDER,
	                               PAGE_NOACCESS, NULL, 0);
	if (!fast_base)
		return false;

	/* Each granule whose bytes find () gives to one RAM or ROM, as for
	 * the page table: the first region touching it decides */
	for (g = 0; g < NUM_GRANULES; g++) {
		uint32_t lo = g << GRANULE_BITS, hi = lo + (uint32_t) granule - 1;
		const Region *reader = NULL, *writer = NULL;
		bool read_set = false, write_set = false;

		for (const Region &r : regions) {
			if (r.hi < lo || r.lo > hi)
				continue;
			if (!read_set && (r.flags & HL_REGION_R)) {
				reader = &r;
				read_set = true;
			}
			if (!write_set && (r.flags & HL_REGION_W)) {
				writer = &r;
				write_set = true;
			}
		}
		if (!reader || reader->lo > lo || reader->hi < hi ||
		    !(reader->flags & HL_REGION_DIRECT) || (reader->flags & HL_REGION_LOG_R) ||
		    reader->buf->byte_order () == Buffer::BE32 || !reader->buf->shared_section () ||
		    (reader->mask & (granule - 1)) != granule - 1 ||
		    (lo & reader->mask) + granule > reader->buf->size ())
			continue;

		{
			bool writable = writer == reader && !(reader->flags & HL_REGION_LOG_W);
			uint8_t *at = fast_base + lo;
			void *view;

			/* Its own placeholder, then the view in its place */
			VirtualFree (at, granule, MEM_RELEASE | MEM_PRESERVE_PLACEHOLDER);
			view = map ((HANDLE) reader->buf->shared_section (), GetCurrentProcess (), at,
			            lo & reader->mask, granule, MEM_REPLACE_PLACEHOLDER,
			            writable ? PAGE_READWRITE : PAGE_READONLY, NULL, 0);
			if (!view) {
				set_fastmem (false);
				return false;
			}
			fast_views.push_back (view);
			fast_read[g >> 3] |= (uint8_t) (1u << (g & 7));
			if (writable)
				fast_write[g >> 3] |= (uint8_t) (1u << (g & 7));
		}
	}
	return true;
#else
	(void) on;
	return !on;
#endif
}

void
Mmap::set_page_table (bool on)
{
	use_pages = on;
	layout_version++;
	if (on) {
		build_pages (read_pages, HL_REGION_R, HL_REGION_LOG_R);
		build_pages (write_pages, HL_REGION_W, HL_REGION_LOG_W);
	} else {
		read_pages.clear ();
		write_pages.clear ();
	}
	if (wide_read)
		fill_wide ();
	/* The traps' views as the table reads */
	if (trap_base && on)
		build_traps ();
	else if (trap_base)
		free_traps ();
}

void
Mmap::make_wide () const
{
	const size_t size = sizeof (intptr_t) << (32 - PAGE_BITS);

	if (wide_read)
		return;
#ifdef _WIN32
	wide_read = (intptr_t *) VirtualAlloc (NULL, size, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
	wide_write = (intptr_t *) VirtualAlloc (NULL, size, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
	wide_write_all = (intptr_t *) VirtualAlloc (NULL, size, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
#else
	wide_read = (intptr_t *) calloc (1, size);
	wide_write = (intptr_t *) calloc (1, size);
	wide_write_all = (intptr_t *) calloc (1, size);
#endif
	if (!wide_read || !wide_write || !wide_write_all)
		HL_ABORT ("out of memory for the page tables");
	fill_wide ();
}

/* Each page of the tables at its aliases; those that held one before
 * cleared (a table made again), the others left untouched (not committed) */
void
Mmap::fill_wide () const
{
	for (uint32_t page = 0; page < NUM_PAGES; page++)
		for (unsigned k = 0; k < WIDE_ALIASES; k++) {
			const uint32_t at = (k << (29 - PAGE_BITS)) | page;
			uint8_t *r = page < read_pages.size () ? read_pages[page] : NULL;
			uint8_t *w = page < write_pages.size () ? write_pages[page] : NULL;

			if (r || wide_read[at])
				wide_read[at] = wide_bias (r, at);
			if (w || wide_write[at])
				wide_write[at] = wide_write_entry (w, page, at);
			if (w || wide_write_all[at])
				wide_write_all[at] = wide_bias (w, at);
		}
}

bool
Mmap::guard (uint32_t lo, uint32_t hi, std::function<void ()> hit)
{
	uint32_t p;

	if (!use_pages || fast_base || hi < lo || hi >= (NUM_PAGES << PAGE_BITS))
		return false;
	for (p = lo >> PAGE_BITS; p <= hi >> PAGE_BITS; p++) {
		bool already = false;

		for (const Guarded &g : guarded)
			already |= g.page == p;
		if (already)
			continue;
		guarded.push_back (Guarded { p, read_pages[p], write_pages[p] });
		read_pages[p] = write_pages[p] = NULL;
		trap_page (p);
		if (wide_read)
			for (unsigned k = 0; k < WIDE_ALIASES; k++) {
				const uint32_t at = (k << (29 - PAGE_BITS)) | p;

				wide_read[at] = 0;
				wide_write[at] = 0;
				wide_write_all[at] = 0;
			}
	}
	guard_ranges.push_back (std::make_pair (lo, hi));
	guard_hit = hit;
	return true;
}

void
Mmap::code_page (uint32_t page, bool on)
{
	if (page >= NUM_PAGES)
		return;
	if (code_pages.size () < NUM_PAGES)
		code_pages.assign (NUM_PAGES, 0);
	code_pages[page] = on ? 1 : 0;
	if (trap_base)
		trap_page (page);
	if (wide_write) {
		uint8_t *w = use_pages && page < write_pages.size () ? write_pages[page] : NULL;

		for (unsigned k = 0; k < WIDE_ALIASES; k++) {
			const uint32_t at = (k << (29 - PAGE_BITS)) | page;

			if (w || wide_write[at])
				wide_write[at] = wide_write_entry (w, page, at);
		}
	}
}

void
Mmap::unguard ()
{
	for (const Guarded &g : guarded) {
		read_pages[g.page] = g.read;
		write_pages[g.page] = g.write;
		trap_page (g.page);
		if (wide_read)
			for (unsigned k = 0; k < WIDE_ALIASES; k++) {
				const uint32_t at = (k << (29 - PAGE_BITS)) | g.page;

				wide_read[at] = wide_bias (g.read, at);
				wide_write[at] = wide_write_entry (g.write, g.page, at);
				wide_write_all[at] = wide_bias (g.write, at);
			}
	}
	guarded.clear ();
	guard_ranges.clear ();
	guard_hit = nullptr;
}

Mmap::~Mmap ()
{
	set_fastmem (false);
	free_traps ();
#ifdef _WIN32
	if (wide_read)
		VirtualFree (wide_read, 0, MEM_RELEASE);
	if (wide_write)
		VirtualFree (wide_write, 0, MEM_RELEASE);
	if (wide_write_all)
		VirtualFree (wide_write_all, 0, MEM_RELEASE);
#else
	free (wide_read);
	free (wide_write);
	free (wide_write_all);
#endif
}

int
Mmap::add_ram (uint32_t lo, uint32_t hi, uint32_t mask, uint32_t flags,
               Buffer *buf, const char *name)
{
	flags |= HL_REGION_DIRECT | HL_REGION_RW | HL_REGION_SIZE_ALL;
	return add (lo, hi, mask, flags, buf, NULL, name);
}

int
Mmap::add_rom (uint32_t lo, uint32_t hi, uint32_t mask, uint32_t flags,
               Buffer *buf, const char *name)
{
	HL_ASSERT (!(flags & HL_REGION_W));
	flags |= HL_REGION_DIRECT | HL_REGION_R | HL_REGION_SIZE_ALL;
	return add (lo, hi, mask, flags, buf, NULL, name);
}

int
Mmap::add_dev (uint32_t lo, uint32_t hi, uint32_t mask, uint32_t flags,
               Device *dev, const char *name)
{
	HL_ASSERT (!(flags & HL_REGION_DIRECT));
	return add (lo, hi, mask, flags, NULL, dev, name);
}

Mmap::Region *
Mmap::find (uint32_t addr, uint32_t flags)
{
	HL_ASSERT ((flags & ~HL_REGION_RW) == 0);

	/* The last one found again, when no region before it overlaps it:
	 * the first one there all the same (TA's FIFO, a store queue's eight
	 * words, searched each among some fifty) */
	Region *last = flags == HL_REGION_W ? last_w : flags == HL_REGION_R ? last_r : NULL;

	/* Its granule's region, or none, at once */
	if ((flags == HL_REGION_W || flags == HL_REGION_R) && addr < (NUM_GRANULES << GRANULE_BITS) &&
	    !granule_r.empty ()) {
		const int32_t k = (flags == HL_REGION_W ? granule_w : granule_r)[addr >> GRANULE_BITS];

		if (k >= 0)
			return &regions[(size_t) k];
		if (k == GRANULE_NONE)
			return NULL;
	}
	if (last && addr >= last->lo && addr <= last->hi)
		return last;
	for (Region &region : regions)
		if (addr >= region.lo && addr <= region.hi &&
		    (region.flags & flags)) {
			if (flags == HL_REGION_W && region.first_w)
				last_w = &region;
			else if (flags == HL_REGION_R && region.first_r)
				last_r = &region;
			return &region;
		}
	return NULL;
}

bool
Mmap::window (uint32_t addr, Window *win)
{
	Region *region = find (addr, HL_REGION_R);

	if (!region || !(region->flags & HL_REGION_DIRECT) ||
	    (region->flags & HL_REGION_LOG_R) ||
	    region->buf->byte_order () == Buffer::BE32 ||
	    region->buf->size () <= region->mask)
		return false;
	win->lo = region->lo;
	win->hi = region->hi;
	win->mask = region->mask;
	win->base = (const uint8_t *) region->buf->ptr (0);
	return true;
}

const char *
Mmap::rom_at (uint32_t addr)
{
	Region *region = find (addr, HL_REGION_R);

	return region && region->buf && !(region->flags & HL_REGION_W) ? region->name.c_str () : NULL;
}

int
Mmap::get (unsigned size, uint32_t addr, void *data)
{
	Region *region;

	HL_ASSERT (data != NULL);
	HL_ASSERT (is_size_valid (size));

	if (fast (fast_read, addr)) {
		memcpy (data, fast_base + addr, size);
		return 0;
	}
	if (!guard_ranges.empty ())
		guard_check (addr & 0x1FFFFFFF);
	if (use_pages && addr < (NUM_PAGES << PAGE_BITS)) {
		const uint8_t *page = read_pages[addr >> PAGE_BITS];
		if (page) {
			uint32_t in_page = addr & ((1u << PAGE_BITS) - 1);

			/* Misaligned, over the page's end: the next page may be
			 * another buffer, or none */
			if (in_page + size > (1u << PAGE_BITS)) {
				for (unsigned i = 0; i < size; i++)
					get (1, addr + i, (uint8_t *) data + i);
				return 0;
			}
			memcpy (data, page + in_page, size);
			return 0;
		}
	}

	region = find (addr, HL_REGION_R);
	if (!region || !(region->flags & get_size_flag_for_size (size)))
		return -1;

	if (region->flags & HL_REGION_LOG_R)
		HL_MACH_LOG (mach, "%s R%u %08X", region->name.c_str (), size * 8, addr);

	if (region->flags & HL_REGION_DIRECT) {
		uint32_t offs = addr & region->mask;

		/* Misaligned, over the buffer's end */
		if (offs + size > region->buf->size ()) {
			set_ptr (data, size, 0);
			return 0;
		}
		set_ptr (data, size, region->buf->get (size, offs));
		return 0;
	}

	return region->dev->get (size, addr, data);
}

int
Mmap::put (unsigned size, uint32_t addr, uint64_t data)
{
	Region *region;

	HL_ASSERT (is_size_valid (size));

	if (fast (fast_write, addr)) {
		memcpy (fast_base + addr, &data, size);
		return 0;
	}
	if (!guard_ranges.empty ())
		guard_check (addr & 0x1FFFFFFF);
	if (use_pages && addr < (NUM_PAGES << PAGE_BITS)) {
		uint8_t *page = write_pages[addr >> PAGE_BITS];
		if (page) {
			uint32_t in_page = addr & ((1u << PAGE_BITS) - 1);

			if (in_page + size > (1u << PAGE_BITS)) {
				for (unsigned i = 0; i < size; i++)
					put (1, addr + i, (data >> (i * 8)) & 0xFF);
				return 0;
			}
			memcpy (page + in_page, &data, size);
			return 0;
		}
	}

	region = find (addr, HL_REGION_W);
	if (!region)
		return -1;

	if (!(region->flags & get_size_flag_for_size (size)))
		return -1;

	if (region->flags & HL_REGION_LOG_W)
		HL_MACH_LOG (mach, "%s W%u %08X = %llX", region->name.c_str (), size * 8, addr,
		             (unsigned long long) data);

	if (region->flags & HL_REGION_DIRECT) {
		uint32_t offs = addr & region->mask;

		if (offs + size <= region->buf->size ())
			region->buf->put (size, offs, data);
		return 0;
	}

	return region->dev->put (size, addr, data);
}

int
Mmap::put_words (uint32_t addr, const uint32_t *words, unsigned n)
{
	Region *region;
	unsigned i;
	int ret = 0;

	if (!guard_ranges.empty ())
		guard_check (addr & 0x1FFFFFFF);
	/* All in a RAM's page (a store queue's 32 bytes sent to RAM or to a
	 * texture): copied at once, as the put ()s would one by one (a page
	 * in the table is guarded nowhere) */
	if (n) {
		const uint32_t last = addr + 4 * (n - 1);

		if (fast (fast_write, addr) && fast (fast_write, last)) {
			memcpy (fast_base + addr, words, 4 * n);
			return 0;
		}
		if (use_pages && last < (NUM_PAGES << PAGE_BITS) && (addr >> PAGE_BITS) == (last >> PAGE_BITS)) {
			uint8_t *page = write_pages[addr >> PAGE_BITS];

			if (page) {
				memcpy (page + (addr & ((1u << PAGE_BITS) - 1)), words, 4 * n);
				return 0;
			}
		}
	}
	/* All in a device's region, unlogged, that takes 4 bytes: its put ()s
	 * at once; else one put () a word, as before */
	region = (fast (fast_write, addr) || (use_pages && addr < (NUM_PAGES << PAGE_BITS) &&
	          write_pages[addr >> PAGE_BITS])) ? NULL : find (addr, HL_REGION_W);
	if (region && region->dev && !(region->flags & HL_REGION_DIRECT) &&
	    !(region->flags & HL_REGION_LOG_W) && (region->flags & get_size_flag_for_size (4)) &&
	    addr + 4 * (n - 1) <= region->hi) {
		return region->dev->put_words (addr, words, n);
	}
	for (i = 0; i < n; i++)
		ret |= put (4, addr + i * 4, words[i]);
	return ret;
}

} /* namespace hl */
