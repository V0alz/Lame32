#include "fs/vfs/vfs.h"
#include "libk/kheap.h"

vfs_node_t* vfs_root = 0;
static vfs_node_t mount_directory;
static dirent_t namespace_dirent;
static bool mount_directory_initialized;

typedef struct vfs_mount_entry
{
    vfs_node_t node;
    char path[128];
    struct vfs_mount_entry* next;
} vfs_mount_entry_t;

static vfs_mount_entry_t* mount_entries;

static bool mount_directory_contains( const char* name )
{
    if( !mount_directory.ptr || !mount_directory.ptr->readdir )
        return false;

    for( u32int index = 0; ; index++ )
    {
        dirent_t* entry = mount_directory.ptr->readdir( mount_directory.ptr, index );
        if( !entry )
            return false;

        if( strcmp( entry->name, name ) == 0 )
            return true;
    }
}

static void namespace_set_dirent_name( const char* name )
{
    u32int i = 0;
    while( i < sizeof(namespace_dirent.name) - 1 && name[i] )
    {
        namespace_dirent.name[i] = name[i];
        i++;
    }

    namespace_dirent.name[i] = '\0';
}

static vfs_node_t* vfs_mounted_root( vfs_node_t* node )
{
    while( node && (node->flags & FS_MOUNTPOINT) && node->ptr )
        node = node->ptr;

    return node;
}

static dirent_t* mount_directory_readdir( vfs_node_t* node, u32int index )
{
    u32int visible_index = 0;
    if( node->ptr && node->ptr->readdir )
    {
        for( u32int backing_index = 0; ; backing_index++ )
        {
            dirent_t* entry = node->ptr->readdir( node->ptr, backing_index );
            if( !entry )
                break;
                
            if( visible_index++ == index )
                return entry;
        }
    }

    vfs_mount_entry_t* entry = mount_entries;
    while( entry )
    {
        if( entry->node.parent != &mount_directory )
        {
            entry = entry->next;
            continue;
        }

        if( mount_directory_contains( entry->node.name ) )
        {
            entry = entry->next;
            continue;
        }

        if( visible_index++ == index )
            break;

        entry = entry->next;
    }

    if( !entry )
        return 0;

    namespace_set_dirent_name( entry->node.name );
    namespace_dirent.ino = entry->node.inode;
    return &namespace_dirent;
}

static vfs_node_t* mount_directory_finddir( vfs_node_t* node, char* name )
{
    for( vfs_mount_entry_t* entry = mount_entries; entry; entry = entry->next )
        if( entry->node.parent == &mount_directory && strcmp( name, entry->node.name ) == 0 )
            return &entry->node;

    return node->ptr && node->ptr->finddir ? node->ptr->finddir( node->ptr, name ) : 0;
}

static void mount_directory_init( void )
{
    memset( (u8int*)&mount_directory, 0, sizeof(mount_directory) );
    strcpy( mount_directory.name, "mnt" );
    mount_directory.flags = FS_DIRECTORY;
    mount_directory.readdir = mount_directory_readdir;
    mount_directory.finddir = mount_directory_finddir;
    mount_directory.parent = vfs_root;
    if( vfs_root && vfs_root->finddir )
    {
        vfs_node_t* backing_directory = vfs_root->finddir( vfs_root, "mnt" );
        if( backing_directory && (backing_directory->flags & 0x07) == FS_DIRECTORY )
        {
            mount_directory.ptr = backing_directory;
        }
    }
    
    mount_directory_initialized = true;
}

bool vfs_set_root( vfs_node_t* filesystem )
{
    if( !filesystem || (filesystem->flags & 0x07) != FS_DIRECTORY )
        return false;

    while( mount_entries )
    {
        vfs_mount_entry_t* entry = mount_entries;
        mount_entries = entry->next;
        kfree( entry );
    }

    filesystem->parent = 0;
    vfs_root = filesystem;
    mount_directory_init();

    return true;
}

static bool vfs_split_path( const char* path, char* parent_path, char* name )
{
    if( !path || path[0] != '/' || path[1] == '\0' )
        return false;

    u32int length = 0;
    while( path[length] )
    {
        if( length >= sizeof(((vfs_mount_entry_t*)0)->path) - 1 )
            return false;

        length++;
    }

    if( path[length - 1] == '/' )
        return false;

    u32int component_start = 1;
    u32int last_separator = 0;
    for( u32int i = 1; i <= length; i++ )
    {
        if( path[i] != '/' && path[i] != '\0' )
            continue;

        u32int component_length = i - component_start;
        if( component_length == 0 || component_length >= sizeof(((vfs_node_t*)0)->name) )
            return false;

        if( (component_length == 1 && path[component_start] == '.') || (component_length == 2 && path[component_start] == '.' && path[component_start + 1] == '.') )
            return false;

        if( path[i] == '/' )
        {
            last_separator = i;
            component_start = i + 1;
        }
    }

    u32int parent_length = last_separator ? last_separator : 1;
    if( parent_length >= 128 )
        return false;

    for( u32int i = 0; i < parent_length; i++ )
        parent_path[i] = path[i];

    parent_path[parent_length] = '\0';

    u32int name_start = last_separator ? last_separator + 1 : 1;
    u32int name_length = length - name_start;
    for( u32int i = 0; i < name_length; i++ )
        name[i] = path[name_start + i];

    name[name_length] = '\0';
    return true;
}

static bool vfs_build_child_path( vfs_node_t* parent, const char* name, char* path )
{
    vfs_node_t* components[64];
    u32int count = 0;
    u32int name_length = 0;

    if( !parent || !name || !name[0] )
        return false;

    while( name[name_length] )
    {
        if( name[name_length] == '/' || name_length >= sizeof(parent->name) - 1 )
            return false;

        name_length++;
    }

    if( (name_length == 1 && name[0] == '.') || (name_length == 2 && name[0] == '.' && name[1] == '.') )
        return false;

    while( parent && parent != vfs_root )
    {
        if( count == sizeof(components) / sizeof(components[0]) )
            return false;

        components[count++] = parent;
        parent = parent->parent;
    }

    if( parent != vfs_root )
        return false;

    u32int length = 0;
    path[length++] = '/';

    while( count )
    {
        const char* component = components[--count]->name;
        u32int component_length = 0;
        while( component_length < sizeof(components[0]->name) && component[component_length] )
            component_length++;

        if( component_length == 0 || length + component_length + 1 >= 128 )
            return false;

        if( length > 1 )
            path[length++] = '/';

        for( u32int i = 0; i < component_length; i++ )
            path[length + i] = component[i];

        length += component_length;
    }

    if( length + name_length + (length > 1 ? 1 : 0) >= 128 )
        return false;

    if( length > 1 )
        path[length++] = '/';

    for( u32int i = 0; i < name_length; i++ )
        path[length + i] = name[i];

    path[length + name_length] = '\0';
    return true;
}

static vfs_mount_entry_t* vfs_mount_find( const char* path )
{
    for( vfs_mount_entry_t* entry = mount_entries; entry; entry = entry->next )
        if( strcmp( entry->path, path ) == 0 )
            return entry;

    return 0;
}

static bool vfs_resolve_path( const char* path, vfs_node_t** result )
{
    if( !path || path[0] != '/' || !vfs_root )
        return false;

    if( path[1] == '\0' )
    {
        *result = vfs_root;
        return true;
    }

    vfs_node_t* node = vfs_root;
    const char* component = path + 1;
    while( *component )
    {
        char name[128];
        u32int length = 0;
        while( component[length] && component[length] != '/' )
        {
            if( length >= sizeof(name) - 1 )
                return false;

            name[length] = component[length];
            length++;
        }

        if( length == 0 )
            return false;

        name[length] = '\0';

        node = finddir_fs( node, name );
        if( !node )
            return false;

        component += length;
        if( *component == '/' )
        {
            component++;
            if( !*component || (node->flags & 0x07) != FS_DIRECTORY )
                return false;
        }
    }

    *result = node;
    return true;
}

vfs_node_t* vfs_lookup( const char* path )
{
    vfs_node_t* node = 0;
    return vfs_resolve_path( path, &node ) ? node : 0;
}

bool vfs_mount( const char* path, vfs_node_t* filesystem )
{
    char parent_path[128];
    char name[128];
    if( !filesystem || (filesystem->flags & 0x07) != FS_DIRECTORY || !vfs_root || !vfs_split_path( path, parent_path, name ) )
        return false;

    vfs_node_t* parent = 0;
    if( !vfs_resolve_path( parent_path, &parent ) || (parent->flags & 0x07) != FS_DIRECTORY )
        return false;

    char mount_path[128];
    u32int path_length = 0;
    while( path[path_length] )
    {
        mount_path[path_length] = path[path_length];
        path_length++;
    }
    mount_path[path_length] = '\0';
    if( vfs_mount_find( mount_path ) )
        return false;

    if( parent == vfs_root && strcmp( name, "mnt" ) == 0 )
        return false;

    vfs_node_t* target = finddir_fs( parent, name );
    if( target )
    {
        if( (target->flags & 0x07) != FS_DIRECTORY || (target->flags & FS_MOUNTPOINT) )
            return false;
    }
    else if( parent != &mount_directory )
        return false;

    vfs_mount_entry_t* entry = (vfs_mount_entry_t*)kmalloc( sizeof(vfs_mount_entry_t) );
    if( !entry )
        return false;

    memset( (u8int*)entry, 0, sizeof(vfs_mount_entry_t) );

    for( u32int i = 0; name[i]; i++ )
        entry->node.name[i] = name[i];

    for( u32int i = 0; mount_path[i]; i++ )
        entry->path[i] = mount_path[i];
    entry->node.flags = FS_DIRECTORY | FS_MOUNTPOINT;
    entry->node.ptr = filesystem;
    entry->node.inode = filesystem->inode;
    entry->node.parent = parent;

    vfs_mount_entry_t** tail = &mount_entries;
    while( *tail )
        tail = &(*tail)->next;

    *tail = entry;
    return true;
}

bool vfs_unmount( const char* path )
{
    char parent_path[128];
    char name[128];
    if( !vfs_split_path( path, parent_path, name ) )
        return false;

    char mount_path[128];
    u32int path_length = 0;
    while( path[path_length] )
    {
        mount_path[path_length] = path[path_length];
        path_length++;
    }
    mount_path[path_length] = '\0';

    vfs_mount_entry_t** link = &mount_entries;
    while( *link && strcmp( (*link)->path, mount_path ) != 0 )
        link = &(*link)->next;
    if( !*link )
        return false;

    u32int prefix_length = path_length;
    for( vfs_mount_entry_t* entry = mount_entries; entry; entry = entry->next )
    {
        u32int i = 0;
        while( i < prefix_length && entry->path[i] == mount_path[i] )
            i++;
        if( entry != *link && i == prefix_length && entry->path[i] == '/' )
            return false;
    }

    vfs_mount_entry_t* removed = *link;
    *link = removed->next;
    kfree( removed );
    return true;
}

void open_fs( vfs_node_t* node, u8int read, u8int write )
{
    (void)read;
    (void)write;
    node = vfs_mounted_root( node );

    if( node && node->open )
        node->open( node );
}

void close_fs( vfs_node_t* node )
{
    node = vfs_mounted_root( node );
    if( node && node->close )
        node->close( node );
}

u32int read_fs( vfs_node_t* node, u32int offset, u32int size, u8int* buffer )
{
    node = vfs_mounted_root( node );
    if( node && node->read )
        return node->read( node, offset, size, buffer );

    return 0;
}

u32int write_fs( vfs_node_t* node, u32int offset, u32int size, u8int* buffer )
{
    node = vfs_mounted_root( node );
    if( node && node->write )
        return node->write( node, offset, size, buffer );

    return 0;
}

dirent_t* readdir_fs( vfs_node_t* node, u32int index )
{
    if( node && (node->flags & 0x07) == FS_DIRECTORY )
    {
        if( node == vfs_root )
        {
            if( !mount_directory_initialized )
                mount_directory_init();

            if( index == 0 )
            {
                namespace_set_dirent_name( "mnt" );
                namespace_dirent.ino = 1;
                return &namespace_dirent;
            }

            if( !node->readdir )
                return 0;

            u32int visible_index = 1;
            for( u32int root_index = 0; ; root_index++ )
            {
                dirent_t* entry = node->readdir( node, root_index );
                if( !entry )
                    return 0;

                if( strcmp( entry->name, "mnt" ) == 0 )
                    continue;

                if( visible_index++ == index )
                    return entry;
            }
        }

        if( node->flags & FS_MOUNTPOINT )
            return node->ptr && node->ptr->readdir ? node->ptr->readdir( node->ptr, index ) : 0;

        return node->readdir ? node->readdir( node, index ) : 0;
    }

    return 0;
}

vfs_node_t* finddir_fs( vfs_node_t* node, char* name )
{
    if( !node || !name || (node->flags & 0x07) != FS_DIRECTORY )
        return 0;

    char path[128];
    if( !vfs_build_child_path( node, name, path ) )
        return 0;

    vfs_mount_entry_t* mount = vfs_mount_find( path );
    if( mount )
        return &mount->node;

    if( node == vfs_root && strcmp( name, "mnt" ) == 0 )
    {
        if( !mount_directory_initialized )
            mount_directory_init();

        return &mount_directory;
    }

    vfs_node_t* filesystem_node = vfs_mounted_root( node );
    if( (filesystem_node->flags & 0x07) != FS_DIRECTORY || !filesystem_node->finddir )
        return 0;

    vfs_node_t* found = filesystem_node->finddir( filesystem_node, name );
    if( found )
        found->parent = node;

    return found;
}
