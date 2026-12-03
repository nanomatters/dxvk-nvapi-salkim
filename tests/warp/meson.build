dxc_warp = find_program('dxc', native : true, required : false)
if dxc_warp.found()
  shaders = []
  foreach name : ['plain', 'warp', 'mixed']
    shaders += custom_target('nvapi-' + name,
      input : 'warp.hlsl', output : name + '.h',
      depend_files : files('../../external/nvapi/nvHLSLExtns.h',
                           '../../external/nvapi/nvHLSLExtnsInternal.h',
                           '../../external/nvapi/nvShaderExtnEnums.h'),
      command : [dxc_warp, '-T', 'cs_6_0', '-E', 'main', '-Vn', name, '-D', 'PLAIN=' + (name == 'plain' ? '1' : '0'),
                 '-D', 'MIXED=' + (name == 'mixed' ? '1' : '0'),
                 '-I', meson.project_source_root() / 'external/nvapi', '-Fh', '@OUTPUT@', '@INPUT@'])
  endforeach
  foreach name : ['cluster', 'cluster_raygen', 'cluster_hit']
    shaders += custom_target('nvapi-' + name,
      input : 'cluster.hlsl', output : name + '.h',
      depend_files : files('../../external/nvapi/nvHLSLExtns.h', '../../external/nvapi/nvHLSLExtnsInternal.h',
                           '../../external/nvapi/nvShaderExtnEnums.h'),
      command : [dxc_warp, '-T', name == 'cluster' ? 'cs_6_5' : 'lib_6_5',
                 '-D', name == 'cluster_raygen' ? 'RAYGEN=1' : 'RAYGEN=0', '-D', name == 'cluster_hit' ? 'HIT=1' : 'HIT=0',
                 '-Vn', name, '-I', meson.project_source_root() / 'external/nvapi', '-Fh', '@OUTPUT@', '@INPUT@'])
  endforeach
  warp_test = executable('nvapi-warp-test', ['warp.cpp', shaders], dependencies : [lib_d3d12, lib_dxgi],
    include_directories : [nvapi_headers, vk_headers, dx_headers, nvml_headers], install : false)
  foreach mode : ['default', 'disabled', 'full']
    test('D3D12 warp shader slot ' + mode, warp_test, args : [mode], suite : 'hardware',
         env : ['DXVK_ENABLE_NVAPI=1'])
  endforeach
endif
