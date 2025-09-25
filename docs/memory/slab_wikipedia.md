Title: Slab allocation

URL Source: https://en.wikipedia.org/wiki/Slab_allocation

Published Time: 2006-02-02T00:20:09Z

Markdown Content:
From Wikipedia, the free encyclopedia

**Slab allocation** is a [memory management](https://en.wikipedia.org/wiki/Memory_management "Memory management") mechanism intended for the efficient memory allocation of objects. In comparison with earlier mechanisms, it reduces [fragmentation](https://en.wikipedia.org/wiki/Fragmentation_(computer) "Fragmentation (computer)") caused by allocations and deallocations. This technique is used for retaining allocated memory containing a data object of a certain type for reuse upon subsequent allocations of objects of the same type. It is analogous to an [object pool](https://en.wikipedia.org/wiki/Object_pool "Object pool"), but only applies to memory, not other resources.

Slab allocation was first introduced in the [Solaris](https://en.wikipedia.org/wiki/Solaris_(operating_system) "Solaris (operating system)") 2.4 kernel by [Jeff Bonwick](https://en.wikipedia.org/wiki/Jeff_Bonwick "Jeff Bonwick").[[1]](https://en.wikipedia.org/wiki/Slab_allocation#cite_note-bonwick-1) Bonwick claims the name "Slab" comes from a [Kellogg's](https://en.wikipedia.org/wiki/Kellogg%27s "Kellogg's") cereal commercial [catchphrase](https://en.wikipedia.org/wiki/Catchphrase "Catchphrase") rhyme, "grab a slab".[[2]](https://en.wikipedia.org/wiki/Slab_allocation#cite_note-2)

Slab allocation is now widely used by many Unix and Unix-like operating systems including [FreeBSD](https://en.wikipedia.org/wiki/FreeBSD "FreeBSD")[[3]](https://en.wikipedia.org/wiki/Slab_allocation#cite_note-bsdman-3) and [Linux](https://en.wikipedia.org/wiki/Linux "Linux"),[[4]](https://en.wikipedia.org/wiki/Slab_allocation#cite_note-jones-4) both in the SLAB allocator and its replacement, [SLUB](https://en.wikipedia.org/wiki/SLUB_(software) "SLUB (software)").[[5]](https://en.wikipedia.org/wiki/Slab_allocation#cite_note-babka-5)

Slab allocation significantly reduces the frequency of computationally costly initialization and destruction of kernel data-objects, which can outweigh the cost of allocating memory for them.[[1]](https://en.wikipedia.org/wiki/Slab_allocation#cite_note-bonwick-1) When the kernel creates and deletes objects often, overhead costs of initialization can result in significant performance drops. Object caching leads to less frequent invocation of functions which initialize object state: when a slab-allocated object is released after use, the slab allocation system typically keeps it cached (rather than doing the work of destroying it) ready for re-use next time an object of that type is needed (thus avoiding the work of constructing and initialising a new object).

With slab allocation, a cache for a certain type or size of data object has a number of pre-allocated "slabs" of memory; within each slab there are memory chunks of fixed size suitable for the objects.[[6]](https://en.wikipedia.org/wiki/Slab_allocation#cite_note-silberschatz-6) The slab allocator keeps track of these chunks, so that when it receives a request to allocate memory for a data object of a certain type, usually it can satisfy the request with a free slot (chunk) from an existing slab. When the allocator is asked to free the object's memory, it just adds the slot to the containing slab's list of free (unused) slots. The next call to create an object of the same type (or allocate memory of the same size) will return that memory slot (or some other free slot) and remove it from the list of free slots. This process eliminates the need to search for suitable memory space and greatly alleviates memory fragmentation. In this context, a slab is one or more contiguous pages in the memory containing pre-allocated memory chunks.

The slab allocation algorithm defines the following terms:

1.   **Cache**: cache represents a small amount of very fast memory. A cache is a storage for a specific type of [object](https://en.wikipedia.org/wiki/Object_(computer_science) "Object (computer science)"), such as [semaphores](https://en.wikipedia.org/wiki/Semaphore_(programming) "Semaphore (programming)"), [process](https://en.wikipedia.org/wiki/Process_(computing) "Process (computing)")[descriptors](https://en.wiktionary.org/wiki/descriptor "wikt:descriptor"), [file](https://en.wikipedia.org/wiki/Computer_file "Computer file") objects, etc.
2.   **Slab**: slab represents a contiguous piece of memory, usually made of several virtually contiguous pages. The slab is the actual container of data associated with objects of the specific kind of the containing cache.

When a program sets up a cache, it allocates a number of objects to the slabs associated with that cache. This number depends on the size of the associated slabs.

Slabs may exist in one of the following states:

1.   _empty_– all objects on a slab marked as free
2.   _partial_– slab consists of both used and free objects
3.   _full_– all objects on a slab marked as used

Initially, the system marks each slab as "empty". When the process calls for a new kernel object, the system tries to find a free location for that object on a partial slab in a cache for that type of object. If no such location exists, the system allocates a new slab from contiguous virtual pages and assigns it to a cache. The new object gets allocated from this slab, and its location becomes marked as "partial".

The allocation takes place quickly, because the system builds the objects in advance and readily allocates them from a slab.

Implementation techniques
-------------------------

[[edit](https://en.wikipedia.org/w/index.php?title=Slab_allocation&action=edit&section=3 "Edit section: Implementation techniques")]

A slab represents one memory allocation to the cache from the machine, and whose size is customarily a multiple of the [page size](https://en.wikipedia.org/wiki/Page_size "Page size"). The slab will be divided into a number of entries, which will then be requested by the cache as the client code requests memory for new objects. It is necessary then to keep track of which parts of the slab are free to use and which ones were already occupied. This is generally done using "free lists": lists of free entries in the slab ready to store new objects.

The free list may be a separate data structure, such as an array of indices indicating which entries of the slab are free, or it may be embedded within the slab. The Linux [SLUB](https://en.wikipedia.org/wiki/SLUB_(software) "SLUB (software)") allocator keeps the free list as a linked list of pointers, each of which is stored directly in the free memory area of the slab they represent.[[7]](https://en.wikipedia.org/wiki/Slab_allocation#cite_note-7)

Operating systems may use different slab sizes and internal layouts depending on the size of the objects to be stored. The reason for the large slabs having a different layout from the small slabs is that it allows large slabs to pack better into page-size units, which helps with fragmentation. For example, objects that are at least 1/8 of the page size for a given machine may benefit from a "large slab" size, with explicit free lists, while smaller objects may use a "small slab" setup, embed the free list tracking. Bonwick's original presentation of the slab allocator already made the distinction of layouts for large and small slabs.[[1]](https://en.wikipedia.org/wiki/Slab_allocation#cite_note-bonwick-1)
