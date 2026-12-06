% Generates input vectors and the outputs of the ORIGINAL MATLAB function
% (extracted/hb_sm_local_ctrl_neighbor.m, unmodified) for the C++ comparison.
%
% Every input is a single-precision value, written with 9 significant digits,
% so that the C++ test reads bit-identical inputs. The MATLAB function itself
% computes in double precision, exactly as in the Simulink model.
%
% Run:  matlab -batch "run('generate_vectors.m')"   (from MATLAB_reference)
here = fileparts(mfilename('fullpath'));
addpath(fullfile(here, 'extracted'));
out_dir = fullfile(here, '..', 'validation_results');
if ~exist(out_dir, 'dir'), mkdir(out_dir); end

rng(20261206, 'twister');
V = zeros(0, 5, 'single');   % m_arm, i_arm, vc_self, vc_prev, vc_next

% 1. Examples of the specification
V = [V; single([0.5  1 9 9.5 9.5; 0.5 0 9 9.5 9.5; 0.5 -1 9 9.5 9.5])];

% 2. Structured sweep
for m = single(0:0.125:1)
    for i = single([-10 -5 -2 -1 -0.5 -0.1 -0.01 0 0.01 0.1 0.5 1 2 5 10])
        for e = single(-3:0.1875:3)
            for d = single([0 0.4])
                vs = single(9.6);
                V(end+1, :) = [m, i, vs, vs + e + d, vs + e - d]; %#ok<SAGROW>
            end
        end
    end
end

% 3. Random vectors over the operating range
n = 20000;
m  = single(rand(n, 1));
i  = single(16 * rand(n, 1) - 8);
vs = single(6 + 7 * rand(n, 1));
vp = single(6 + 7 * rand(n, 1));
vn = single(6 + 7 * rand(n, 1));
V = [V; m, i, vs, vp, vn];

% 4. Values as they travel on the bus (12 bit, 160 V and +/-20 A full scale)
n = 20000;
vcode = @(k) single(k) * single(160) / single(4095);
icode = @(k) single(k) * single(40) / single(4095) - single(20);
ks = randi([200 330], n, 1);
V = [V; single(rand(n, 1)), icode(randi([1024 3071], n, 1)), vcode(ks), ...
     vcode(ks + randi([-12 12], n, 1)), vcode(ks + randi([-12 12], n, 1))];

% 5. Saturation
V = [V; single([0.95 8 6 13 13; 0.05 -8 6 13 13; 1 0 9 9 9; 0 0 9 9 9])];

N = 5;
sm_id = 3;
duty = zeros(size(V, 1), 1);
for k = 1:size(V, 1)
    % The other entries of Vc_arm are deliberately unrelated values: the
    % function must only use Vc_arm(sm_id), Vc_prev and Vc_next.
    Vc_arm = double([111 222 0 333 444]);
    Vc_arm(sm_id) = double(V(k, 3));
    duty(k) = hb_sm_local_ctrl_neighbor(sm_id, double(V(k, 1)), double(V(k, 2)), ...
        Vc_arm, double(V(k, 4)), double(V(k, 5)), N);
end

fid = fopen(fullfile(out_dir, 'matlab_vectors.csv'), 'w');
fprintf(fid, 'm_arm,i_arm,vc_self,vc_prev,vc_next,matlab_duty\n');
for k = 1:size(V, 1)
    fprintf(fid, '%.9g,%.9g,%.9g,%.9g,%.9g,%.17g\n', V(k, 1), V(k, 2), V(k, 3), ...
        V(k, 4), V(k, 5), duty(k));
end
fclose(fid);
fprintf('MATLAB %s: %d vectors written\n', version, size(V, 1));
fprintf('Examples: %.7f %.7f %.7f\n', duty(1), duty(2), duty(3));
