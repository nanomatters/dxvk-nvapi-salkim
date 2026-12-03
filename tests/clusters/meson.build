dxc = find_program('dxc', native : true, required : false)
if dxc.found()
  shaders = []
  foreach shader, profile : {'trace' : 'cs_6_5', 'arguments' : 'cs_6_0', 'pipeline' : 'lib_6_5'}
    args = shader == 'pipeline' ? ['-D', 'NV_SHADER_EXTN_SLOT=u127'] : ['-E', 'main']
    shaders += custom_target('cluster-' + shader,
      input : shader + '.hlsl',
      output : shader + '.h',
      depend_files : files('../../external/nvapi/nvHLSLExtns.h',
                           '../../external/nvapi/nvHLSLExtnsInternal.h',
                           '../../external/nvapi/nvShaderExtnEnums.h'),
      command : [dxc, '-T', profile, args, '-Vn', 'cluster_' + shader,
                 '-I', meson.project_source_root() / 'external/nvapi', '-Fh', '@OUTPUT@', '@INPUT@'])
  endforeach
  shaders += custom_target('cluster-pipeline-dxr',
    input : 'pipeline.hlsl', output : 'pipeline_dxr.h',
    command : [dxc, '-T', 'lib_6_5', '-Vn', 'cluster_pipeline_dxr', '-Fh', '@OUTPUT@', '@INPUT@'])
  shaders += custom_target('partitioned-trace',
    input : 'partitioned_trace.hlsl', output : 'partitioned_trace.h',
    command : [dxc, '-T', 'cs_6_5', '-E', 'main', '-Vn', 'ptlas_trace', '-Fh', '@OUTPUT@', '@INPUT@'])
  clusters = executable('nvapi-cluster-test', ['clusters.cpp', 'partitioned_tlas.cpp', shaders],
    dependencies : [lib_dxgi, lib_d3d12],
    include_directories : [nvapi_headers, vk_headers, dx_headers, nvml_headers],
    install : false)
  test('Trace an updated partitioned TLAS', clusters, args : ['--ptlas'], suite : 'hardware',
       env : ['DXVK_ENABLE_NVAPI=1', 'DXVK_NVAPI_D3D12_NV_SHADER_EXTN=1'])
  test('Partitioned TLAS without shader extensions', clusters, args : ['--ptlas'], suite : 'hardware',
       env : ['DXVK_ENABLE_NVAPI=1', 'DXVK_NVAPI_D3D12_NV_SHADER_EXTN=0'])
  test('Partitioned TLAS unavailable', clusters, args : ['--ptlas-unavailable'], suite : 'hardware',
       env : ['DXVK_ENABLE_NVAPI=1', 'DXVK_NVAPI_D3D12_NV_SHADER_EXTN=1',
              'VKD3D_DISABLE_EXTENSIONS=VK_NV_partitioned_acceleration_structure'])
  test('Trace clusters in a translated partition', clusters, args : ['--clustered-ptlas'], suite : 'hardware',
       env : ['DXVK_ENABLE_NVAPI=1', 'DXVK_NVAPI_D3D12_NV_SHADER_EXTN=1'])
  test('Read cluster IDs with the default shader slot', clusters, suite : 'hardware',
       env : ['DXVK_ENABLE_NVAPI=1', 'DXVK_NVAPI_D3D12_NV_SHADER_EXTN='])
  test('Two ray tracing clusters', clusters, suite : 'hardware',
       env : ['DXVK_ENABLE_NVAPI=1', 'DXVK_NVAPI_D3D12_NV_SHADER_EXTN=1'])
  test('Cluster traversal without shader extensions', clusters, args : ['--standard-dxr'], suite : 'hardware',
       env : ['DXVK_ENABLE_NVAPI=1', 'DXVK_NVAPI_D3D12_NV_SHADER_EXTN=0'])
  test('Cluster operations unavailable', clusters, args : ['--expect-unavailable'], suite : 'hardware',
       env : ['DXVK_ENABLE_NVAPI=1', 'DXVK_NVAPI_D3D12_NV_SHADER_EXTN=1',
              'VKD3D_DISABLE_EXTENSIONS=VK_NV_cluster_acceleration_structure'])
endif
