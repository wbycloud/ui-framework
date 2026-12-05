/* These lists use the same allocations and validation as ordinary registration.
 * Replacing a group never tears down other registrations or their handler data. */
static int same_group(const char *owner,const char *id)
{return owner && !strcmp(owner,id);}

static void move_group(ui_host_t *from,ui_host_t *to,const char *group)
{
    ui_menu_entry_t **m=&from->menus;
    while(*m){
        ui_menu_entry_t *item=*m;
        if(!same_group(item->contribution,group)){m=&item->next;continue;}
        *m=item->next;item->next=to->menus;to->menus=item;
    }
    ui_command_entry_t **c=&from->commands;
    while(*c){
        ui_command_entry_t *command=*c;
        if(!same_group(command->menu_contribution,group)){c=&command->next;continue;}
        *c=command->next;command->next=to->commands;to->commands=command;
    }
}

static ui_status_t menu_update_ready(ui_host_t *host)
{
    if(!host || !ui_language_thread_ok(host))return UI_STATUS_INVALID_ARGUMENT;
    if(host->dispatch_blocked)return UI_STATUS_CANCELLED;
    if(host->dispatch_depth || host->menu_updating || host->menu_open_path)return UI_STATUS_PENDING;
    return UI_STATUS_OK;
}

static int chord_conflict(ui_host_t *host,ui_command_entry_t *cmd)
{
    if(!cmd->shortcut_key)return 0;
    for(ui_command_entry_t *c=host->commands;c;c=c->next)
        if(c!=cmd && c->shortcut_key==cmd->shortcut_key &&
           c->shortcut_modifiers==cmd->shortcut_modifiers)return 1;
    return 0;
}

static int valid_chord(uint32_t key,uint32_t mods)
{return key<=255 && !(mods&~7u) && (key || !mods);}

static void menu_updated(ui_host_t *host)
{
    ui_menus_commands_changed(host);
    (void)ui_host_emit_event(host,"ui.commands.changed","{}");
}

ui_status_t ui_host_replace_menu_contribution(ui_host_t *host,const char *group,
    const ui_menu_contribution_item_t *items,size_t count)
{
    ui_status_t status=menu_update_ready(host);
    if(status!=UI_STATUS_OK)return status;
    if(!group || !*group || (count && !items))return UI_STATUS_INVALID_ARGUMENT;
    if(count>UI_MENU_MAX_ITEMS)return UI_STATUS_LIMIT_EXCEEDED;
    for(ui_pending_request_t *p=host->pending;p;p=p->next){
        ui_command_entry_t *c=find_command(host,p->command_id);
        if(c && same_group(c->menu_contribution,group))return UI_STATUS_PENDING;
    }
    /* An independent menu or toolbar may refer to an existing group command. */
    for(ui_toolbar_item_entry_t *t=host->toolbar_items;t;t=t->next){
        ui_command_entry_t *c=find_command(host,t->command_id);
        if(c && same_group(c->menu_contribution,group))return UI_STATUS_ALREADY_EXISTS;
    }
    for(ui_menu_entry_t *m=host->menus;m;m=m->next){
        ui_command_entry_t *c=find_command(host,m->command_id);
        if(c && same_group(c->menu_contribution,group) && !same_group(m->contribution,group))
            return UI_STATUS_ALREADY_EXISTS;
    }
    ui_host_t previous={0},incoming={0};
    for(size_t i=0;i<count;++i){
        const ui_command_desc_t *cmd=&items[i].command;
        const ui_menu_item_desc_t *menu=&items[i].menu;
        if(cmd->size!=sizeof(*cmd)||menu->size!=sizeof(*menu)||!cmd->id||!menu->command_id||
           strcmp(cmd->id,menu->command_id)||!valid_chord(cmd->shortcut_key,cmd->shortcut_modifiers)){
            status=UI_STATUS_INVALID_ARGUMENT;break;
        }
        ui_command_entry_t *existing=find_command(host,cmd->id);
        if((existing && !same_group(existing->menu_contribution,group)) || ui_capabilities_has_id(host,cmd->id)){
            status=UI_STATUS_ALREADY_EXISTS;break;
        }
        status=ui_host_register_command(&incoming,cmd);if(status!=UI_STATUS_OK)break;
        status=ui_host_register_menu_item(&incoming,menu);if(status!=UI_STATUS_OK)break;
        for(ui_menu_entry_t *m=host->menus;m;m=m->next)
            if(!same_group(m->contribution,group)&&!strcmp(m->id,menu->id)){status=UI_STATUS_ALREADY_EXISTS;break;}
        if(status!=UI_STATUS_OK)break;
        incoming.commands->menu_contribution=ui_strdup(group);
        if(!incoming.commands->menu_contribution){status=UI_STATUS_OUT_OF_MEMORY;break;}
        incoming.menus->contribution=incoming.commands->menu_contribution;
    }
    if(status==UI_STATUS_OK){
        host->menu_updating=1;
        move_group(host,&previous,group);move_group(&incoming,host,group);
        for(ui_command_entry_t *c=host->commands;c;c=c->next)
            if(same_group(c->menu_contribution,group)&&chord_conflict(host,c)){status=UI_STATUS_ALREADY_EXISTS;break;}
        if(status==UI_STATUS_OK)status=ui_shell_update_menu(host);
        if(status!=UI_STATUS_OK){move_group(host,&incoming,group);move_group(&previous,host,group);}
        host->menu_updating=0;
    }
    free_menus(incoming.menus);free_commands(incoming.commands);
    free_menus(previous.menus);free_commands(previous.commands);
    if(status==UI_STATUS_OK)menu_updated(host);
    return status;
}

ui_status_t ui_host_set_command_shortcuts(ui_host_t *host,const ui_command_shortcut_change_t *changes,size_t count)
{
    typedef struct shortcut_before {ui_command_entry_t *cmd;uint32_t key,mods;int custom;} shortcut_before;
    ui_status_t status=menu_update_ready(host);
    if(status!=UI_STATUS_OK || !count)return status;
    if(!changes)return UI_STATUS_INVALID_ARGUMENT;
    shortcut_before *before=calloc(count,sizeof(*before));
    if(!before)return UI_STATUS_OUT_OF_MEMORY;
    size_t applied=0;
    host->menu_updating=1;
    for(size_t i=0;i<count;++i){
        if(!changes[i].command_id || !valid_chord(changes[i].key,changes[i].modifiers)){status=UI_STATUS_INVALID_ARGUMENT;break;}
        ui_command_entry_t *c=find_command(host,changes[i].command_id);
        if(!c){status=UI_STATUS_NOT_FOUND;break;}
        if(c->capability_generated||c->menu_contribution){status=UI_STATUS_PERMISSION_DENIED;break;}
        for(size_t j=0;j<i;++j)if(before[j].cmd==c){status=UI_STATUS_INVALID_ARGUMENT;break;}
        if(status!=UI_STATUS_OK)break;
        before[i]=(shortcut_before){c,c->shortcut_key,c->shortcut_modifiers,c->shortcut_custom};
        c->shortcut_key=changes[i].key;c->shortcut_modifiers=changes[i].modifiers;c->shortcut_custom=1;++applied;
    }
    if(status==UI_STATUS_OK)
        for(size_t i=0;i<count;++i)if(chord_conflict(host,before[i].cmd)){status=UI_STATUS_ALREADY_EXISTS;break;}
    if(status==UI_STATUS_OK)status=ui_shell_update_menu(host);
    if(status!=UI_STATUS_OK)for(size_t i=0;i<applied;++i){
        ui_command_entry_t *c=before[i].cmd;c->shortcut_key=before[i].key;
        c->shortcut_modifiers=before[i].mods;c->shortcut_custom=before[i].custom;
    }
    host->menu_updating=0;free(before);
    if(status==UI_STATUS_OK)menu_updated(host);
    return status;
}
